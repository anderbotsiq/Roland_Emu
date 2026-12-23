"""engine.py: a page's sounds, all loaded at once in the Zynthian's own chains, and which of them the keyboard plays.

The chains are the Zynthian's, made by its own chain manager and named with a mark: one for all the XV-3080's sounds,
which are the parts of a Performance, and one for each other sound.  They hear the keyboard only through libsetlist.so
(setlist.c), which comes into the Zynthian's MIDI router by its two last device inputs.  A page after another keeps the
chains it can use again.

One thread loads, and between loads looks after what may change: a keyboard plugged in, a snapshot opened over it."""
import ctypes
import glob
import json
import logging
import os
import queue
import re
import threading
import time

import zynautoconnect
from zyncoder.zyncore import lib_zyncore
from zyngine import zynthian_lv2
from zyngine.zynthian_engine_jalv import zynthian_engine_jalv
from zyngui import zynthian_gui_config

from . import data
from .data import XV

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = HERE + "/libsetlist.so"
MARK = "♪ "
ZMIP_XV, ZMIP_OTHERS = 22, 23
LEVEL = 0.8                    # a chain's fader as the Zynthian leaves it: a pad's volume of 100
XV_PARTS = 16
FX_APART = 0.03
XV_PRESETS = "/zynthian/zynthian-plugins/lv2/roland-xv3080-presets.lv2"
XV_URI = "https://github.com/anderbotsiq/roland-emu#xv3080"
XV_PATCH = [XV_URI + "-patch-PR-A-001", None, "PR-A 001", XV_URI + "-banco-Patch-PR-A"]
XV_SEVERAL = [XV_URI + "-performance-PR-A-001", None, "PR-A 001 Seq:Template", XV_URI + "-banco-Performance"]
XV_SEVERAL_BANK = [XV_URI + "-banco-Performance", None, "Performance", None]
NEVER = ("AE", "MD", "CL")     # more than one chain to a sound, or no sound at all


def hear_ready():
    """The plugin writes "roland-xv3080: ready" once its machine has started; what is played or chosen before is lost.
    The Zynthian reads each line it writes, and the engine it is of is marked."""
    if hasattr(zynthian_engine_jalv, "setlist_ready"):
        return
    parse = zynthian_engine_jalv.proc_poll_parse_line

    def proc_poll_parse_line(self, line):
        if line.startswith("roland-xv3080: ready"):
            self.setlist_ready = True
        return parse(self, line)
    zynthian_engine_jalv.setlist_ready = False
    zynthian_engine_jalv.proc_poll_parse_line = proc_poll_parse_line


class Refused(Exception):
    """what the user is told"""


class Record:
    def __init__(self, cid, chain, proc):
        self.cid, self.chain, self.proc = cid, chain, proc
        self.motor = proc.eng_code
        self.key = None
        self.level = None


def key_of(sound):
    return (sound["motor"], str(sound["id"]))


def level_of(pad, sound):
    return max(0, min(127, round(pad["volume"] * sound["volume"] / 100)))


class Engine:
    def __init__(self, zyngui):
        self.zyngui = zyngui
        self.sm, self.cm = zyngui.state_manager, zyngui.chain_manager
        self.lib = ctypes.CDLL(LIB)
        if self.lib.setlist_open(b"Setlist") != 0:
            raise RuntimeError("o JACK não aceitou o Setlist")
        self.lib.setlist_connect(b"Setlist:xv", b"ZynMidiRouter:dev%d_in" % ZMIP_XV)
        self.lib.setlist_connect(b"Setlist:outros", b"ZynMidiRouter:dev%d_in" % ZMIP_OTHERS)
        for z in (ZMIP_XV, ZMIP_OTHERS):
            lib_zyncore.zmip_set_flags(z, 0)      # not a keyboard: no chain is preferred and the UI hears it once
        self.records = []
        self.parts = []            # of the XV-3080: ((msb, lsb, program), level) of each part that is set
        self.boards = None
        self.warm = set()          # the patches this XV-3080 has already played, with their effects
        self.page = None           # as it is loaded
        self.places = []           # for each pad, where its keys go
        self.current = -1
        self.failed = {}           # pad: why it does not sound
        self.fx, self.fx_wanted, self.fx_next = [0, 0, 0], 0, 0
        self.report = {}
        self.busy = None           # (done, of how many, of what)
        self.on_change = lambda: None
        self.quiet = False
        self.heard = set()         # the keyboards that are connected
        self._hush_busy()
        self._addresses = None
        self.jobs = queue.Queue()
        self.was = []
        self.thread = threading.Thread(target=self._run, name="setlist", daemon=True)
        self.thread.start()

    def _hush_busy(self):
        """While a page loads the Setlist says so on its own screen: the Zynthian's loading screen would hide it."""
        start = self.sm.start_busy

        def start_busy(clid, message=None, details=None, tts=True):
            if self.quiet and threading.current_thread() is self.thread:
                message = None
            return start(clid, message, details, tts)
        self.sm.start_busy = start_busy

    # ------------------------------------------------------------ the finger's side: now, and in no one's way

    def choose(self, n):
        """the keyboard plays pad n from its next key on; what sounds goes on"""
        if not (0 <= n < len(self.places)) or not self.places[n]:
            return False
        five = [v for p in self.places[n] for v in p]
        self.lib.setlist_choose(n, len(self.places[n]), (ctypes.c_int * len(five))(*five))
        self.current = n
        xv = [p[1] for p in self.places[n] if p[0] == 0]
        if xv:
            self.fx_wanted = xv[0] + 1
            self._effects()
        cid = self._chain_of(n)
        if cid is not None:
            self.cm.set_active_chain_by_id(cid)
        return True

    def _chain_of(self, n):
        out, channel = self.places[n][0][:2]
        for r in self.records:
            if (r.motor == XV) == (out == 0) and (out == 0 or r.chain.midi_chan == channel):
                return r.cid
        return None

    def sounding(self):
        """the pads that still have a key or a pedal down, the chosen one apart"""
        bits = self.lib.setlist_sounding()
        return [n for n in range(data.PADS) if bits >> n & 1 and n != self.current]

    def _effects(self):
        """A Performance has one multi-effect, one chorus and one reverb: they are set as the chosen part's own patch
        has them, and only while the machine holds no note, so that none is heard to change.  One at a time, a moment
        apart: each has the machine write a program for its effects processor, and the three at once are late."""
        if self.busy or self.fx_wanted == 0 or self.lib.setlist_busy() & 1:
            return
        now = time.monotonic()
        k = next((k for k in range(3) if self.fx[k] != self.fx_wanted), None)
        r = self._xv()
        if k is not None and r and now >= self.fx_next:
            self.fx[k] = self.fx_wanted
            self.fx_next = now + FX_APART
            self._dt1(r, (0x10, 0, 0, (0x30, 0x33, 0x34)[k]), self.fx_wanted)

    # ------------------------------------------------------------ the thread

    def load(self, page, then=None, select=0):
        self.jobs.put((self._load, (page, select), then))

    def do(self, work, then=None, *args):
        """work(*args) on the thread; then(result, error) on the UI's"""
        self.jobs.put((work, args, then))

    def _run(self):
        last = 0
        while not self.zyngui.exit_flag:
            try:
                work, args, then = self.jobs.get(timeout=0.02)
            except queue.Empty:
                try:
                    self._effects()
                    self._look_after(time.monotonic() - last > 1)
                    if time.monotonic() - last > 1:
                        last = time.monotonic()
                except Exception:
                    logging.exception("setlist")
                    time.sleep(1)
                continue
            result = error = None
            try:
                result = work(*args)
            except Refused as e:
                error = str(e)
            except Exception as e:
                logging.exception("setlist")
                error = "%s: %s" % (type(e).__name__, e)
            if then:
                zynthian_gui_config.top.after_idle(lambda t=then, r=result, e=error: t(r, e))

    def there(self):
        return bool(self.records) and all(self.cm.chains.get(r.cid) is r.chain for r in self.records)

    def _look_after(self, slowly):
        if self.records and not self.there():
            # a snapshot was opened, or the chains cleaned: the keyboard is the Zynthian's again
            self.lib.setlist_listen(0)
            self._cores(free=True)
            self.records, self.places, self.page, self.current, self.parts, self.boards = [], [], None, -1, [], None
            zynthian_gui_config.top.after_idle(self.on_change)
        if not self.records:
            self.lib.setlist_listen(0)
            return
        active = self.cm.active_chain
        ours = active is None or active.chain_id == 0 or any(active is r.chain for r in self.records)
        self.lib.setlist_listen(1 if ours and self.page is not None else 0)
        if slowly:
            self._keyboards()
            self._routes()
            self._cores()

    def _keyboards(self):
        there = set()
        for z in range(ZMIP_XV):
            port = zynautoconnect.devices_in[z]
            if port is not None and self.sm.ctrldev_manager.is_input_device_available_to_chains(z):
                there.add((port.name, id(port)))
        for name, _ in there - self.heard:
            self.lib.setlist_connect(name.encode(), b"Setlist:in")
        self.heard = there

    def _cores(self, free=False):
        """Beside the other engines the XV-3080 misses JACK's turn at full chords, where one of them has taken the core
        of one of its two threads: it gets two cores, and the others the other two.  With many others all share all."""
        every = set(range(os.cpu_count()))
        others = {id(r.proc.engine) for r in self.records if r.motor != XV}
        apart = not free and len(every) == 4 and self._xv() and 0 < len(others) <= 6
        for r in self.records:
            try:
                pid = r.proc.engine.proc.pid
                want = every if not apart else {2, 3} if r.motor == XV else {0, 1}
                for t in os.listdir("/proc/%d/task" % pid):
                    if os.sched_getaffinity(int(t)) != want:
                        os.sched_setaffinity(int(t), want)
            except (AttributeError, OSError):
                pass
        # and this program's own JACK threads (mixer, router): each would come before the XV-3080's second thread
        for t in os.listdir("/proc/self/task"):
            try:
                want = {0, 1} if apart else every
                if os.sched_getscheduler(int(t)) == os.SCHED_FIFO and os.sched_getaffinity(int(t)) != want:
                    os.sched_setaffinity(int(t), want)
            except OSError:
                pass

    def _routes(self):
        for cid, chain in list(self.cm.chains.items()):
            z = chain.zmop_index
            if z is None or not chain.is_midi():
                continue
            mine = next((r for r in self.records if r.chain is chain), None)
            want = {ZMIP_XV: bool(mine and mine.motor == XV), ZMIP_OTHERS: bool(mine and mine.motor != XV)}
            if mine:
                want.update({k: False for k in range(ZMIP_XV)})
            for zmip, yes in want.items():
                if bool(lib_zyncore.zmop_get_route_from(z, zmip)) != yes:
                    lib_zyncore.zmop_set_route_from(z, zmip, 1 if yes else 0)

    # ------------------------------------------------------------ a page

    def _load(self, page, select):
        started = self.began = time.monotonic()
        self.times = []
        self.quiet = True
        self.sm.start_busy("setlist")
        try:
            return self._load_page(page, select, started)
        finally:
            self.busy = None
            self.quiet = False
            self.sm.end_busy("setlist")
            zynthian_gui_config.top.after_idle(self.on_change)

    def _step(self, done, all_, what):
        self.busy = (done, all_, what)
        self.times.append((round(time.monotonic() - self.began, 1), what))
        zynthian_gui_config.top.after_idle(self.on_change)

    def _load_page(self, page, select, started):
        xv, others = [], []        # what is to be there, each once
        plan = []                  # for each pad, for each of its sounds: which of them, keys, transposition
        self.failed = {}
        for n, pad in enumerate(page["quadros"]):
            here = []
            for (low, high), s in zip(data.ranges(pad) if pad else [], pad["sons"] if pad else []):
                level = level_of(pad, s)
                if s["motor"] == XV:
                    address = self.address(s["id"])
                    if address is None:
                        self.failed[n] = "o XV-3080 não tem mais o timbre %s" % s["timbre"]
                        continue
                    one, list_ = (address, level), xv
                else:
                    one, list_ = (key_of(s), level), others
                if one not in [w[0] for w in list_]:
                    list_.append((one, s, pad["nome"]))
                here.append((list_ is others, [w[0] for w in list_].index(one), low, high, pad["transp"] + s["transp"]))
            plan.append(here)
        boards = data.boards(page)
        if len(boards) > 2:
            raise Refused("a página usa %d placas SRX, e o XV-3080 só tem 2 lugares" % len(boards))
        if len(xv) > XV_PARTS:
            raise Refused("a página usa %d timbres do XV-3080, e ele só toca 16" % len(xv))
        if len(others) + bool(xv) > 15:
            raise Refused("a página usa sons demais: cabem 15, fora os do XV-3080")

        steps = len(others) + (2 if xv else 0) + 1
        self._step(0, steps, "")
        self.lib.setlist_listen(0)
        self.lib.setlist_let_go()
        time.sleep(0.02)
        self.page, self.places, self.current = None, [], -1

        mine = [r for r in self.records if self.cm.chains.get(r.cid) is r.chain] or self._adopt()
        if not mine:
            self._put_aside()
        # what stays as it is, what stays with another sound, what goes
        free, use = list(mine), {}
        xv_rec = next((r for r in free if r.motor == XV), None) if xv else None
        if xv_rec:
            free.remove(xv_rec)
        for exact in (True, False):
            for k, (one, s, name) in enumerate(others):
                if k in use:
                    continue
                r = next((r for r in free if r.motor == s["motor"] and (r.key == one[0] or not exact)), None)
                # one already right for a sound still to come is left for it
                if r:
                    free.remove(r)
                    use[k] = r
        for r in free:
            self.cm.remove_chain(r.cid, True, True)
        self.records = ([xv_rec] if xv_rec else []) + list(use.values())
        done = 0

        if xv:
            self._step(done, steps, "XV-3080")
            if not xv_rec:
                xv_rec = self._make(XV, 0xffff, "XV-3080")
                self.parts, self.boards, self.fx, self.warm = [], None, [0, 0, 0], set()
            self._xv_parts(xv_rec, [w[0] for w in xv], boards, lambda: self._step(done + 1, steps, "XV-3080"))
            warming = threading.Thread(target=self._warm_up, args=(xv_rec,), name="setlist-warm", daemon=True)
            warming.start()
            done += 2
        taken = {r.chain.midi_chan for r in self.records} | {zynthian_gui_config.master_midi_channel}
        taken |= {c.midi_chan for c in self.cm.chains.values()}
        for k, (one, s, name) in enumerate(others):
            self._step(done, steps, name)
            r = use.get(k)
            if not r:
                channel = next(c for c in range(16) if c not in taken)
                taken.add(channel)
                try:
                    r = use[k] = self._make(s["motor"], channel, name)
                except Refused as e:
                    for n, here in enumerate(plan):
                        if any(h[0] and h[1] == k for h in here):
                            self.failed[n] = str(e)
            if r and r.key != one[0]:
                if not self._sound(r, s):
                    for n, here in enumerate(plan):
                        if any(h[0] and h[1] == k for h in here):
                            self.failed[n] = "%s não abriu" % s["timbre"]
                    r.key = None
            if r:
                self.cm.set_chain_title(r.cid, MARK + name)
                self._fader(r, one[1])
            done += 1
        self._step(done, steps, "")
        if xv:
            warming.join()
        zynautoconnect.request_audio_connect(True)
        zynautoconnect.request_midi_connect(True)
        self._keyboards()
        self._routes()
        for r in self.records:
            every = (ctypes.c_uint8 * 128)(*[1 if n not in (0, 32) and n < 120 else 0 for n in range(128)])
            lib_zyncore.zmop_set_cc_route(r.chain.zmop_index, every)
        for here in plan:
            to = []
            for other, k, low, high, up in here:
                if not other:
                    to.append((0, k, low, high, up))
                elif use.get(k):
                    to.append((1, use[k].chain.midi_chan, low, high, up))
            self.places.append(to)
        self.page = page
        first = next((n for n in [select] + list(range(data.PADS)) if 0 <= n < data.PADS and self.places[n]), -1)
        self.busy = None
        if first >= 0:
            self.choose(first)
        self.lib.setlist_listen(1)
        self.report = {"pagina": page["nome"], "segundos": round(time.monotonic() - started, 2), "partes_xv": len(xv),
                       "chains": len(self.records), "placas": boards, "falhas": self.failed}
        logging.info("setlist: %s", self.report)
        try:
            with open("/run/roland-setlist.json", "w") as f:
                json.dump(dict(self.report, lugares=self.places, passos=self.times), f)
        except OSError:
            pass
        return self.report

    def _put_aside(self):
        """What is open goes, as when a snapshot is opened, but is kept first, out of the user's snapshots."""
        others = [cid for cid, c in self.cm.chains.items() if cid != 0]
        if not others:
            return
        os.makedirs(data.DIR, exist_ok=True)
        before = self.sm.last_snapshot_fpath
        self.sm.save_snapshot(data.DIR + "/antes-do-setlist.zss")
        self.sm.last_snapshot_fpath = before
        for cid in others:
            if cid in self.cm.chains:
                self.cm.remove_chain(cid, True, True)

    def is_back(self):
        return any(cid and (c.title or "").startswith(MARK) for cid, c in list(self.cm.chains.items()))

    def _adopt(self):
        """The Setlist's chains of the last time, brought back by the Zynthian as it started.  Not a Virtual JV: one
        with a sound of an expansion board, opened that way, stayed mute whatever it was given; made anew it plays."""
        out = []
        for cid, chain in list(self.cm.chains.items()):
            if cid and (chain.title or "").startswith(MARK) and chain.synth_slots:
                if chain.synth_slots[0][0].eng_code == "JV/VirtualJV":
                    self.cm.remove_chain(cid, True, True)
        for cid, chain in self.cm.chains.items():
            if cid and (chain.title or "").startswith(MARK) and chain.synth_slots:
                r = Record(cid, chain, chain.synth_slots[0][0])
                info = r.proc.preset_info
                if info and r.motor != XV:
                    r.key = (r.motor, str(info[0]))
                out.append(r)
        self.parts, self.boards, self.fx, self.warm = [], None, [0, 0, 0], set()
        return out

    def _make(self, motor, channel, name):
        cid = self.cm.add_chain(None, channel, False, False, None, MARK + name, None, True)
        if cid is None:
            raise Refused("o Zynthian não criou a chain de %s" % name)
        proc = self.cm.add_processor(cid, motor)
        if not proc:
            self.cm.remove_chain(cid)
            raise Refused("o motor %s não abriu" % data.engine_name(motor))
        self.cm.add_processor(cid, "MI")
        self.cm.rebuild_optimisation_cache()
        chain = self.cm.chains[cid]
        z = chain.zmop_index
        for zmip in range(ZMIP_XV):
            lib_zyncore.zmop_set_route_from(z, zmip, 0)
        r = Record(cid, chain, proc)
        self.records.append(r)
        return r

    def _sound(self, r, s):
        """a bank and a preset by the Zynthian's own functions, as if chosen in its lists"""
        p = r.proc
        try:
            if s.get("banco_info"):
                p.set_bank_by_info(list(s["banco_info"]))
                try:
                    p.load_preset_list()
                except Exception:
                    logging.exception("setlist: presets")
            ok = p.set_preset(list(s["timbre_info"]), True, True)
        except Exception:
            logging.exception("setlist: %s", s["timbre"])
            ok = False
        if ok is False or ok is None and r.motor in ("FS", "SF"):
            return False
        r.key = key_of(s)
        r.level = None
        return True

    def _fader(self, r, level):
        if r.level != level:
            r.level = level
            r.chain.zynmixer_proc.controllers_dict["level"].set_value(min(1.0, LEVEL * level / 100))

    # ------------------------------------------------------------ the XV-3080

    def _xv(self):
        return next((r for r in self.records if r.motor == XV), None)

    def _dt1(self, r, at, *values):
        body = list(at) + list(values)
        m = [0xf0, 0x41, 0x10, 0x00, 0x10, 0x12] + body + [-sum(body) % 128, 0xf7]
        lib_zyncore.zmop_send_midi_event(r.chain.zmop_index, (ctypes.c_uint8 * len(m))(*m), len(m))

    def _xv_parts(self, r, want, boards, halfway):
        """want: ((bank, bank, program), level) for each part"""
        engine, ctrl = r.proc.engine, r.proc.controllers_dict
        fresh = self.boards is None
        # a plugin just opened has yet to say its controls' numbers and to start its machine, and what comes before is lost
        until = time.monotonic() + 30
        while not engine.setlist_ready or any(ctrl[s].graph_path is None for s in ("slot_e", "slot_f")):
            if time.monotonic() > until:
                raise Refused("o XV-3080 não respondeu")
            time.sleep(0.05)
        there = [int(ctrl[s].value or 0) for s in ("slot_e", "slot_f")]
        missing = [b for b in boards if b not in there]
        if missing:
            slots = [k for k in (0, 1) if there[k] not in boards]
            for k, b in zip(slots, missing):
                c = ctrl[("slot_e", "slot_f")[k]]
                engine.proc_cmd("set %s %.6f" % (c.graph_path, b))
                there[k] = b
            # the plugin says the board is there once the machine has started again with it
            until = time.monotonic() + 30
            while time.monotonic() < until and [int(ctrl[s].value or 0) for s in ("slot_e", "slot_f")] != there:
                time.sleep(0.05)
            else:
                if time.monotonic() >= until:
                    raise Refused("as placas SRX não entraram no XV-3080")
            fresh = True
        self.boards = boards
        halfway()
        if fresh:
            self.parts, self.fx = [], [0, 0, 0]
            if not missing:
                time.sleep(0.8)
            r.proc.set_bank_by_info(XV_SEVERAL_BANK)
            r.proc.load_preset_list()
            engine.set_preset(r.proc, XV_PATCH)       # from a Patch, so that the Performance is chosen anew
            time.sleep(0.5)
            r.proc.set_preset(XV_SEVERAL, True, True)
            time.sleep(1.2)
            # two channels heard, and the plugin takes them for sixteen parts instead of a keyboard on one
            for channel in (0, 1, 0, 1):
                lib_zyncore.zmop_send_ccontrol_change(r.chain.zmop_index, channel, 11, 127)
                time.sleep(0.01)
        old = self.parts
        for n in range(XV_PARTS):
            now = want[n] if n < len(want) else None
            was = old[n] if n < len(old) else "?" if fresh else None
            if now == was:
                continue
            at = (0x10, 0x00, 0x20 + n)
            if now is None:
                self._dt1(r, at + (0x01,), 0)
            elif was in (None, "?") or was[0] != now[0]:
                (msb, lsb, program), level = now
                self._dt1(r, at + (0x00,), n, 1)
                self._dt1(r, at + (0x04,), msb, lsb, program, level, 64)
                self._dt1(r, at + (0x1d,), 127, 127, 13)       # its chorus, its reverb, and out by its own effect
            else:
                self._dt1(r, at + (0x07,), now[1])
            time.sleep(0.012)
        self.parts = list(want)
        time.sleep(0.25)

    def _warm_up(self, r):
        """The plugin translates the machine's code as it first runs, and a patch's first chord and first use of its
        effects would miss JACK's turn: they are played here, with the chain's fader down, while the rest loads."""
        cold = [(n, p[0]) for n, p in enumerate(self.parts) if p[0] not in self.warm]
        if not cold:
            return
        fader = r.chain.zynmixer_proc.controllers_dict["level"]
        level = fader.value
        z = r.chain.zmop_index
        keys = (36, 43, 48, 55, 60, 64, 67, 72, 79, 84)
        try:
            fader.set_value(0)
            time.sleep(0.05)
            # twice: the effects' programs are kept in pieces, and the second time finds what the first missed
            for hold, n, address in [(0.25, *c) for c in cold] + [(0.1, *c) for c in cold]:
                for at in (0x30, 0x33, 0x34):
                    self._dt1(r, (0x10, 0, 0, at), n + 1)
                time.sleep(0.05)
                for k in keys:
                    lib_zyncore.zmop_send_note_on(z, n, k, 100)
                time.sleep(hold)
                for k in keys:
                    lib_zyncore.zmop_send_note_off(z, n, k, 0)
                time.sleep(0.05)
                self.warm.add(address)
            self.fx = [0, 0, 0]
            time.sleep(1.2)                  # the last one's release and reverb
        except Exception:
            logging.exception("setlist: warming up")
        finally:
            fader.set_value(level)

    def address(self, preset):
        """bank and program of one of the XV-3080's presets"""
        if self._addresses is None:
            self._addresses = {}
            for f in glob.glob(XV_PRESETS + "/*.ttl"):
                with open(f, encoding="utf-8") as t:
                    for m in re.finditer(r'^<([^>]+)>\n(.*?) \.$', t.read(), re.M | re.S):
                        v = dict(re.findall(r'lv2:symbol "(\w+)" ; pset:value ([\d.-]+)', m.group(2)))
                        if v.get("modo") == "0.0" and "program" in v:
                            self._addresses[m.group(1)] = tuple(int(float(v[k])) for k in ("bank_msb", "bank_lsb", "program"))
        return self._addresses.get(preset)

    # ------------------------------------------------------------ what there is to choose from

    def engines(self):
        """by kind, the user's own first"""
        first = (XV, "JV/VirtualJV", "FS", "SF")
        out = [(c, i) for c, i in self.cm.engine_info.items() if i["TYPE"] == "MIDI Synth" and i["ENABLED"] and c not in NEVER]
        return sorted(out, key=lambda e: (first.index(e[0]) if e[0] in first else 9, e[1]["CAT"], e[1]["NAME"].lower()))

    def banks(self, motor):
        """[(name, info)], info None for a heading"""
        cls = self.cm.engine_info[motor]["ENGINE"]
        if motor.startswith("JV/"):
            return [(n, [b.get("bank_url"), None, n, None])
                    for n, b in zynthian_lv2.get_plugin_presets(self.cm.engine_info[motor]["NAME"]).items()
                    if b["presets"] and not (motor == XV and n == "Performance")]
        if motor == "FS":
            return [(b[2], b if b[0] else None) for b in cls.get_bank_filelist(recursion=2)]
        if motor == "SF":
            return [(b[2], list(b) if b[0] else None) for b in cls.get_bank_dirlist(recursion=2)]
        with self._borrowed(motor) as p:
            return [(b[2], list(b) if b[0] is not None else None) for b in p.get_bank_list()]

    def presets(self, motor, bank):
        """[(name, id, info)]"""
        cls = self.cm.engine_info[motor]["ENGINE"]
        if motor.startswith("JV/"):
            all_ = zynthian_lv2.get_plugin_presets(self.cm.engine_info[motor]["NAME"])[bank[2]]["presets"]
            out = [(p["label"].replace("_", " ").strip(), p["url"]) for p in all_]
            return [(n, u, [u, None, n, bank[0]]) for n, u in out if motor != XV or self.address(u)]
        if motor == "FS":
            return [(n, bank[0] + "/" + f, [bank[0] + "/" + f, [b % 128, b // 128, p], n, bank[0]])
                    for b, p, n, f in data.soundfont(bank[0])]
        if motor == "SF":
            return [(p[2], p[0], list(p)) for p in cls._get_preset_list(bank)]
        with self._borrowed(motor) as p:
            p.set_bank_by_info(list(bank))
            p.load_preset_list()
            return [(x[2], x[0], list(x)) for x in p.preset_list if x[2] and x[0]]

    def _borrowed(self, motor):
        """an engine opened only to be asked what it has"""
        cm = self.cm
        quiet = self

        class Borrowed:
            def __enter__(self):
                quiet.quiet = True
                self.p = cm.add_processor(None, motor)
                if not self.p:
                    raise Refused("o motor %s não abriu" % data.engine_name(motor))
                return self.p

            def __exit__(self, *e):
                try:
                    cm.remove_processor(None, self.p)
                    self.p.engine.remove_processor(self.p)
                    cm.stop_unused_engines()
                except Exception:
                    logging.exception("setlist")
                quiet.quiet = False
        return Borrowed()

    @staticmethod
    def sound(motor, bank_name, bank, preset):
        name, id_, info = preset
        return {"motor": motor, "banco": bank_name, "banco_info": bank, "timbre": name, "id": id_, "timbre_info": info,
                "volume": 100, "transp": 0}

    def restore_before(self):
        """what was open before the Setlist's first page"""
        path = data.DIR + "/antes-do-setlist.zss"
        if not os.path.exists(path):
            raise Refused("não há nada guardado de antes do Setlist")
        self.lib.setlist_listen(0)
        self.lib.setlist_let_go()
        self.sm.load_snapshot(path)
        self.sm.last_snapshot_fpath = ""
