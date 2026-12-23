"""screen.py: the Setlist's screen in the Zynthian's UI: fingers, keys, and the edit mode."""
import logging
import time
import tkinter

from PIL import ImageTk

from zyngui import zynthian_gui_config
from zyngui.zynthian_gui_base import zynthian_gui_base

from . import data
from .engine import Engine
from .look import AMBER, GREEN, RED, Look


class zynthian_gui_setlist(zynthian_gui_base):
    def __init__(self):
        super().__init__(topbar=False)
        self.tts_title = "Setlist"
        self.look = Look(self.width, self.height)
        self.canvas = tkinter.Canvas(self.main_frame, bg="#1c2027", bd=0, highlightthickness=0)
        self.canvas.pack(fill=tkinter.BOTH, expand=True)
        self.photo = None
        self.canvas.bind("<Button-1>", self.press)
        self.canvas.bind("<B1-Motion>", self.drag)
        self.canvas.bind("<ButtonRelease-1>", self.release)
        self.canvas.bind("<Button-4>", lambda e: self.wheel(-1))
        self.canvas.bind("<Button-5>", lambda e: self.wheel(1))

        self.engine = Engine(self.zyngui)
        self.engine.on_change = self.changed
        self.setlists, self.said = data.load()
        self.draft = None                    # the setlists being edited
        at = data.state()
        self.bank, self.page, self.sel = at.get("banco", 0), at.get("pagina", 0), at.get("quadro", 0)
        self.loading = False
        self.loaded = None                   # (the page's content) as the engine has it
        self.moving = None
        self.cursor = None
        self.lists = []                      # the edit mode's lists, the last on top
        self.message = None                  # (two lines, until when, colour)
        self.trouble = None                  # why the page did not load, on the screen until it does
        self.shown_as = None
        self.touch = None
        self.repeat = None
        self.later = {}
        self.busy_since = 0
        self.after(300, self.tick)
        self.after(1500, self.come_back)

    # ------------------------------------------------------------ what is where

    @property
    def editing(self):
        return self.draft is not None

    @property
    def all(self):
        return self.draft or self.setlists

    @property
    def banks(self):
        return self.all["bancos"]

    @property
    def pages(self):
        self.bank = max(0, min(self.bank, len(self.banks) - 1))
        return self.banks[self.bank]["paginas"]

    @property
    def here(self):
        pages = self.pages
        self.page = max(0, min(self.page, len(pages) - 1))
        return pages[self.page]

    def is_loaded(self, page):
        return self.loaded is not None and data.heard(self.loaded) == data.heard(page)

    # ------------------------------------------------------------ the Zynthian's side of a screen

    def build_view(self):
        self.shown_as = None
        self.touch = None
        return True

    def show(self):
        super().show()
        self.paint()
        if self.said:
            self.say("Setlist com problema", self.said, RED, 12)
            self.said = None
        if self.loaded is None and not self.loading:
            self.load(self.sel)

    def hide(self):
        self.stop_repeat()
        super().hide()

    def refresh_status(self):
        pass

    def back_action(self):
        if self.lists:
            self.pop()
            return True
        if self.moving is not None:
            self.moving = None
            self.paint()
            return True
        if self.editing:
            self.leave()
            return True
        return False

    def switch_select(self, typ="S"):
        if self.lists:
            k = self.lists[-1].get("on")
            if k is not None:
                self.do_row(k)
        elif self.cursor is not None:
            self.tap_pad(self.cursor)
        return True

    def arrow_left(self):
        if self.lists:
            self.nudge(-1)
        else:
            self.sideways(-1)
        return True

    def arrow_right(self):
        if self.lists:
            self.nudge(1)
        else:
            self.sideways(1)
        return True

    def sideways(self, by):
        """a pad at a time; the page turns, and is silent as it loads, only from its last pad on or its first one back"""
        if self.cursor == (data.PADS - 1 if by > 0 else 0):
            self.turn(by)
        else:
            self.walk(by)

    def arrow_up(self, nudge=1):
        self.walk(-1 if self.lists else -4)
        return True

    def arrow_down(self, nudge=-1):
        self.walk(1 if self.lists else 4)
        return True

    def zynpot_cb(self, i, dval):
        order = zynthian_gui_config.layout["ctrl_order"]
        if i == order[3]:
            self.walk(dval)
        elif i == order[2]:
            if self.lists:
                self.nudge(dval)
            else:
                self.turn(1 if dval > 0 else -1)
        return True

    def cuia_setlist_pad(self, params=None):
        self.after_idle(lambda: self.tap_pad(int(params[0]) - 1))
        return True

    def cuia_setlist_page(self, params=None):
        self.after_idle(lambda: self.turn(int(params[0])))
        return True

    def walk(self, by):
        """the cursor of who has keys and no finger"""
        if self.lists:
            top = self.lists[-1]
            n = len(top["rows"])
            if n:
                top["on"] = max(0, min(n - 1, (top.get("on") if top.get("on") is not None else -1 if by > 0 else n) + by))
                self.reveal(top)
        else:
            at = self.cursor if self.cursor is not None else self.sel - by
            self.cursor = max(0, min(data.PADS - 1, at + by))
        self.paint()

    def nudge(self, by):
        top = self.lists[-1]
        k = top.get("on")
        if k is not None and k < len(top["rows"]):
            f = top["rows"][k].get("more" if by > 0 else "less")
            if f:
                f()
                self.refill()

    # ------------------------------------------------------------ painting

    def view(self):
        page = self.here
        sm = self.state_manager
        v = {"bank": self.banks[self.bank]["nome"], "page": page["nome"], "number": self.page + 1, "pages": len(self.pages),
             "editing": self.editing, "moving": self.moving, "cursor": self.cursor}
        tempo = sm.zynseq.get_tempo()
        v["tempo"] = "%d" % round(tempo) if abs(tempo - round(tempo)) < 0.05 else "%.1f" % tempo
        # as the Zynthian's own bar says it
        load = sm.status_cpu_load
        v["heart"], v["heart_icon"] = GREEN, "heart"
        if sm.status_xrun:
            v["heart"], v["heart_icon"] = RED if sm.status_xrun == 2 else AMBER, "warning"
        elif sm.status_undervoltage or sm.status_overtemp:
            v["heart"], v["heart_icon"] = RED, "warning"
        elif load >= 90:
            v["heart"] = RED
        elif load >= 75:
            v["heart"] = AMBER
        v["pads"] = []
        failed = self.engine.failed if self.engine.page is not None and self.is_loaded(page) else {}
        for n, q in enumerate(page["quadros"]):
            v["pads"].append({"name": q["nome"], "from": failed.get(n) or data.origin(q), "tags": data.tags(q)} if q else None)
        v["selected"] = self.sel if 0 <= self.sel < data.PADS else 0
        still = self.engine.sounding() if self.is_loaded(page) and not self.loading else []
        v["still"] = ", ".join(page["quadros"][n]["nome"] for n in still if page["quadros"][n])
        now = time.monotonic()
        if self.moving is not None:
            v["notice"], v["notice_colour"] = ("Mover: toque o lugar", "toque de novo no mesmo para desistir"), AMBER
        elif self.message and now < self.message[1]:
            v["notice"], v["notice_colour"] = self.message[0], self.message[2]
        elif self.trouble and not self.loading:
            v["notice"], v["notice_colour"] = ("A página não carregou", self.trouble + " · toque num quadro para tentar de novo"), RED
        elif self.loading:
            busy = self.engine.busy or (0, 1, "")
            v["notice"] = ("Carregando", busy[2] or page["nome"])
            v["busy"] = busy[0] / max(1, busy[1])
        return v

    def paint(self, only_if_new=False):
        if not self.shown:
            return
        v = self.view()
        top = self.lists[-1] if self.lists else None
        if only_if_new and not self.touch and (v, id(top)) == self.shown_as:
            return
        self.shown_as = (v, id(top))
        if top:
            for k, r in enumerate(top["rows"]):
                r["on"] = k == top.get("on")
            note = top.get("note", "")
            if self.message and time.monotonic() < self.message[1]:
                note = " · ".join(p for p in self.message[0] if p)
            elif self.loading:
                note = "carregando… " + (self.engine.busy or ("", "", ""))[2]
            img = self.look.list(v, top["title"], top["rows"], top["scroll"], note)
        else:
            img = self.look.main(v)
        if self.photo is None or (self.photo.width(), self.photo.height()) != img.size:
            self.photo = ImageTk.PhotoImage(img)
            self.canvas.delete("all")
            self.canvas.create_image(self.look.left, 0, image=self.photo, anchor="nw")
        else:
            self.photo.paste(img)

    def tick(self):
        """what changes by itself: the tempo, the heart, what still sounds"""
        try:
            self.paint(only_if_new=True)
        except Exception:
            logging.exception("setlist")
        self.after(120 if self.shown else 600, self.tick)

    def changed(self):
        if self.engine.page is None and not self.loading:
            self.loaded = None
        self.paint(only_if_new=True)

    def say(self, big, small="", colour=AMBER, secs=4):
        self.message = ((big, small), time.monotonic() + secs, colour)
        self.paint()

    def in_a_while(self, name, ms, f, *args):
        if name in self.later:
            self.after_cancel(self.later[name])
        self.later[name] = self.after(ms, lambda: (self.later.pop(name, None), f(*args)))

    # ------------------------------------------------------------ pages and pads

    def come_back(self):
        """The Zynthian starts again with the chains it had: where they are the Setlist's, its page is put right."""
        sm = self.state_manager
        if self.zyngui.current_screen in (None, "loading", "splash") or sm.is_busy():
            self.after(700, self.come_back)
            return
        try:
            if self.loaded is None and not self.loading and self.engine.is_back():
                self.load(self.sel)
        except Exception:
            logging.exception("setlist")

    def load(self, select=0):
        """the page that is open, into the engine; asked for again while it loads, it is loaded after"""
        self.sel = select
        if self.loading:
            self.again = True
            return
        page = data.copy_of(self.here)
        self.loading, self.again = True, False
        self.message = None

        def then(report, error):
            self.loading = False
            if self.again or (error is None and not self.editing and data.heard(self.here) != data.heard(page)):
                self.load(self.sel)
                return
            self.loaded = page if error is None else None
            self.trouble = error
            if error:
                logging.error("setlist: a página %s não carregou: %s", page["nome"], error)
            elif self.engine.current >= 0:
                self.sel = self.engine.current
            self.remember()
            self.paint()
        self.engine.load(page, then, select)
        self.paint()

    def remember(self):
        if not self.editing:
            at = dict(banco=self.bank, pagina=self.page, quadro=self.sel)
            self.in_a_while("state", 1500, lambda: self.engine.do(lambda: data.state(**at)))

    def turn(self, by):
        n = len(self.pages)
        if n > 1:
            self.go(self.bank, (self.page + by) % n)

    def go(self, bank, page):
        self.bank, self.page, self.cursor, self.moving = bank, page, None, None
        self.here
        self.load(0)

    def tap_pad(self, n):
        if self.moving is not None:
            self.swap(self.moving, n)
            return
        q = self.here["quadros"][n]
        if not q:
            if self.editing:
                self.choose_engine(n, None)
            else:
                self.cursor = None
                self.say("Quadro vazio", "toque em Editar para pôr um som aqui", secs=2.5)
            return
        self.message = None
        if self.loading:
            self.sel = n
            self.in_a_while("choose", 100, self.choose_after, n)
        else:
            if self.loaded is None:
                self.load(n)
            elif self.engine.choose(n):
                self.sel = n
                self.remember()
            else:
                self.say(q["nome"], self.engine.failed.get(n, "este som não carregou"), RED)
        self.paint()
        if self.editing:
            self.pad_list(n)

    def choose_after(self, n):
        """a pad touched while its page was loading"""
        if self.loading:
            self.in_a_while("choose", 100, self.choose_after, n)
        elif self.engine.choose(n):
            self.sel = n
            self.paint()

    # ------------------------------------------------------------ fingers

    def press(self, e):
        self.cursor = None
        what = self.look.hit(e.x, e.y)
        self.touch = {"what": what, "x": e.x, "y": e.y, "dragged": False, "scroll": self.lists[-1]["scroll"] if self.lists else 0}
        if not what:
            return
        if what[0] == "pad" and not self.editing and not self.lists:
            self.tap_pad(what[1])               # at the finger's touch, not as it lifts
            self.touch["what"] = None
        elif what[0] in ("less", "more"):
            self.step(what)
            self.repeat = self.after(450, self.again_and_again, what)
        elif what[0] == "scroll":
            self.touch["what"] = None
            self.scroll(what[1] * self.look.ROW * 7)
        elif what[0] == "row":
            self.lists[-1]["on"] = what[1]
            self.paint()

    def again_and_again(self, what):
        self.step(what)
        self.repeat = self.after(70, self.again_and_again, what)

    def stop_repeat(self):
        if self.repeat:
            self.after_cancel(self.repeat)
            self.repeat = None

    def drag(self, e):
        t = self.touch
        if not t or not self.lists or self.repeat:
            return
        dy = e.y - t["y"]
        if abs(dy) > 10 * self.look.scale:
            t["dragged"] = True
        if t["dragged"]:
            self.lists[-1]["on"] = None
            self.scroll_to(t["scroll"] - dy / self.look.scale)

    def release(self, e):
        t, self.touch = self.touch, None
        self.stop_repeat()
        if not t or t["dragged"] or not t["what"]:
            return
        what = t["what"]
        if self.look.hit(e.x, e.y) != what:
            if self.lists:
                self.lists[-1]["on"] = None
                self.paint()
            return
        kind = what[0]
        if kind == "row":
            self.lists[-1]["on"] = None
            self.do_row(what[1])
        elif kind == "back":
            self.pop()
        elif kind == "house":
            if self.editing:
                self.leave()
            else:
                self.lists = []
                self.zyngui.show_screen("main_menu")
        elif self.lists:
            pass
        elif kind == "pad":
            self.tap_pad(what[1])
        elif kind == "page":
            self.turn(what[1])
        elif kind == "edit":
            self.edit()
        elif kind == "save":
            self.save()
        elif kind == "cancel":
            self.cancel()
        elif kind == "banks":
            self.bank_list()
        elif kind == "pages":
            self.page_list()

    def wheel(self, by):
        if self.lists:
            self.scroll(by * self.look.ROW)

    # ------------------------------------------------------------ lists

    def push(self, title, fill, note="", keep=None):
        """fill: a function that gives the rows, called again after each change"""
        self.lists.append({"title": title, "fill": fill, "note": note, "scroll": 0, "on": None, "rows": []})
        self.refill()

    def replace(self, title, fill, note=""):
        self.lists.pop()
        self.push(title, fill, note)

    def pop(self, all_=False):
        if self.lists:
            self.lists = [] if all_ else self.lists[:-1]
        self.refill() if self.lists else self.paint()

    def refill(self):
        if self.lists:
            top = self.lists[-1]
            top["rows"] = top["fill"]()
            self.scroll_to(top["scroll"])
        else:
            self.paint()

    def scroll(self, by):
        self.scroll_to(self.lists[-1]["scroll"] + by)

    def scroll_to(self, at):
        top = self.lists[-1]
        top["scroll"] = max(0, min(at, self.look.ROW * len(top["rows"]) - (self.look.BOTTOM - self.look.TOP - 6)))
        self.paint()

    def reveal(self, top):
        y, room = self.look.ROW * top["on"], self.look.BOTTOM - self.look.TOP - 6
        top["scroll"] = max(0, min(max(top["scroll"], y + self.look.ROW - room), y))

    def do_row(self, k):
        rows = self.lists[-1]["rows"]
        if k < len(rows):
            f = rows[k].get("do")
            if f:
                f()
            else:
                self.paint()

    def step(self, what):
        rows = self.lists[-1]["rows"]
        if what[1] < len(rows) and rows[what[1]].get(what[0]):
            rows[what[1]][what[0]]()
            self.refill()

    def sure(self, question, yes, do, note="isto não tem volta depois de salvar"):
        self.push(question, lambda: [{"text": yes, "colour": "#ff8a80", "do": lambda: (self.pop(), do())},
                                     {"text": "Não, voltar", "do": self.pop}], note)

    def write(self, then, text="", most=40):
        """by the Zynthian's own keyboard on the screen"""
        def written(t):
            t = " ".join(t.split())
            if t:
                then(t)
            self.refill()
        self.zyngui.show_keyboard(written, text, most)

    # ------------------------------------------------------------ editing

    def edit(self):
        self.draft = data.copy_of(self.setlists)
        self.cursor = None
        self.say("Modo edição", "toque um quadro para mudar, ou um vazio para pôr um som", secs=6)

    def save(self):
        try:
            data.save(self.draft)
        except Exception as e:
            logging.exception("setlist")
            self.say("Não salvou", str(e), RED, 8)
            return
        self.setlists, self.draft, self.moving, self.lists = self.draft, None, None, []
        self.settle()
        self.say("Salvo", "a versão anterior ficou em setlists/backup", GREEN)

    def cancel(self):
        self.draft, self.moving, self.lists = None, None, []
        self.settle()
        self.say("Edição cancelada", "nada foi mudado")

    def settle(self):
        """back to playing: the page as it is now, where the engine has another"""
        page = self.here
        if not self.is_loaded(page):
            self.load(self.sel)
        self.remember()

    def leave(self):
        if self.draft == self.setlists:
            self.cancel()
            return
        self.push("Sair da edição", lambda: [
            {"text": "Salvar as mudanças", "do": self.save},
            {"text": "Descartar as mudanças", "colour": "#ff8a80", "do": self.cancel},
            {"text": "Continuar editando", "do": self.pop}], "há mudanças que não foram salvas")

    def touched(self, n, own_words=False):
        """pad n is not what it was: heard as soon as nothing more changes"""
        if not own_words:
            q = self.here["quadros"][n]
            if q:
                q.pop("origem", None)
                n_ = len(q["sons"])
                if n_ == 1:
                    q["tipo"] = "som"
                    q.pop("divisoes", None)
        self.sel = n
        self.in_a_while("load", 500, self.load_now)

    def load_now(self):
        self.load(self.sel)

    def swap(self, a, b):
        pads = self.here["quadros"]
        self.moving = None
        if a != b:
            pads[a], pads[b] = pads[b], pads[a]
            self.sel = b
            self.load(b)
        self.paint()

    def pad_list(self, n):
        pad = lambda: self.here["quadros"][n]

        def number(field, low, high, by=1, of=pad):
            def f():
                q = of()
                q[field] = max(low, min(high, q[field] + by))
                self.touched(n, True)
            return f

        def rows():
            q = pad()
            if not q:
                return []
            many = len(q["sons"])
            out = []
            for k, s in enumerate(q["sons"]):
                where = "Som" if many == 1 else "Camada %d" % (k + 1) if q["tipo"] == "camada" else "Teclas %s a %s" % tuple(
                    data.note_name(x) for x in data.ranges(q)[k])
                out.append({"text": "%s: %s" % (where, s["timbre"]), "sub": "%s · %s" % (data.engine_name(s["motor"]), s["banco"]),
                            "tags": [data.tag(s["motor"])],
                            "do": (lambda k=k: self.sound_list(n, k)) if many > 1 else lambda: self.choose_engine(n, 0)})
            if q["tipo"] == "split":
                for k, c in enumerate(q["divisoes"]):
                    def cut(by, k=k):
                        cuts = pad()["divisoes"]
                        low = cuts[k - 1] + 1 if k else 1
                        high = cuts[k + 1] - 1 if k + 1 < len(cuts) else 127
                        cuts[k] = max(low, min(high, cuts[k] + by))
                        self.touched(n)
                    out.append({"text": "Ponto de divisão", "sub": "a primeira tecla do som da direita", "value": data.note_name(c),
                                "less": lambda f=cut: f(-1), "more": lambda f=cut: f(1)})
                out.append({"text": "Dividir na última tecla que toquei", "do": lambda: self.cut_here(n)})
            out += [
                {"text": "Nome: " + q["nome"], "do": lambda: self.write(lambda t: pad().update(nome=t), q["nome"], 30)},
                {"text": "Volume", "sub": "100 é o volume do próprio timbre", "value": str(q["volume"]),
                 "less": number("volume", 0, 127, -1), "more": number("volume", 0, 127)},
                {"text": "Oitava", "value": "%+d" % int(q["transp"] / 12) if abs(q["transp"]) >= 12 else "0",
                 "less": number("transp", -48, 48, -12), "more": number("transp", -48, 48, 12)},
                {"text": "Transposição", "sub": "em semitons, com a oitava", "value": "%+d" % q["transp"] if q["transp"] else "0",
                 "less": number("transp", -48, 48, -1), "more": number("transp", -48, 48)}]
            if q["tipo"] != "split" and many < 8:
                out.append({"text": "Juntar outro som (camada)", "sub": "os dois tocam juntos em todo o teclado",
                            "do": lambda: self.choose_engine(n, None, "camada")})
            if q["tipo"] != "camada" and many < 8:
                out.append({"text": "Dividir o teclado (split)", "sub": "outro som à direita de uma tecla",
                            "do": lambda: self.choose_engine(n, None, "split")})
            out += [{"text": "Mover ou trocar de lugar", "do": lambda: self.move(n)},
                    {"text": "Tirar este som da página", "colour": "#ff8a80",
                     "do": lambda: self.sure("Tirar \"%s\" da página?" % q["nome"], "Sim, tirar", lambda: self.remove(n))}]
            return out
        self.push("Quadro %d" % (n + 1), rows, "o que mudar aqui já se ouve no teclado; só fica gravado em Salvar")

    def sound_list(self, n, k):
        """one of the sounds of a layer or a split"""
        def rows():
            q = self.here["quadros"][n]
            s = q["sons"][k]

            def number(field, low, high, by):
                def f():
                    s[field] = max(low, min(high, s[field] + by))
                    self.touched(n, True)
                return f
            return [{"text": "Trocar o som", "sub": "%s · %s" % (data.engine_name(s["motor"]), s["timbre"]), "tags": [data.tag(s["motor"])],
                     "do": lambda: self.choose_engine(n, k)},
                    {"text": "Volume", "sub": "só deste som", "value": str(s["volume"]),
                     "less": number("volume", 0, 127, -1), "more": number("volume", 0, 127, 1)},
                    {"text": "Oitava", "sub": "só deste som", "value": "%+d" % int(s["transp"] / 12) if abs(s["transp"]) >= 12 else "0",
                     "less": number("transp", -48, 48, -12), "more": number("transp", -48, 48, 12)},
                    {"text": "Transposição", "sub": "só deste som", "value": "%+d" % s["transp"] if s["transp"] else "0",
                     "less": number("transp", -48, 48, -1), "more": number("transp", -48, 48, 1)},
                    {"text": "Tirar este som", "colour": "#ff8a80",
                     "do": lambda: self.sure("Tirar \"%s\"?" % s["timbre"], "Sim, tirar", lambda: self.remove_sound(n, k))}]
        self.push(self.here["quadros"][n]["sons"][k]["timbre"], rows)

    def remove(self, n):
        self.here["quadros"][n] = None
        self.lists = []
        self.load(self.sel)

    def remove_sound(self, n, k):
        q = self.here["quadros"][n]
        q["sons"].pop(k)
        if q.get("divisoes"):
            q["divisoes"].pop(min(k, len(q["divisoes"]) - 1))
        self.touched(n)
        self.pop()

    def move(self, n):
        self.lists = []
        self.moving = n
        self.paint()

    def cut_here(self, n):
        q = self.here["quadros"][n]
        note = self.engine.lib.setlist_last_note()
        if note < 1:
            self.say("Toque uma tecla do teclado primeiro")
            return
        near = min(range(len(q["divisoes"])), key=lambda k: abs(q["divisoes"][k] - note))
        q["divisoes"][near] = note
        q["divisoes"] = sorted(set(q["divisoes"]))
        while len(q["divisoes"]) < len(q["sons"]) - 1:
            q["divisoes"].append(min(127, q["divisoes"][-1] + 1))
        self.touched(n)
        self.refill()

    # ------------------------------------------------------------ choosing a sound: engine, bank, preset

    def choose_engine(self, n, k, how=None):
        """for pad n: in place of its sound k, or one more (how), or the first of an empty pad"""
        rows = [{"text": "Roland XV-3080" if data.engine_name(c) == "XV" else data.engine_name(c), "sub": i["TITLE"] + " · " + i["CAT"],
                 "tags": [data.tag(c)], "do": lambda c=c: self.choose_bank(n, k, how, c)} for c, i in self.engine.engines()]
        what = {"camada": "Som para juntar", "split": "Som para a direita"}.get(how, "Escolher o som")
        self.push(what + ": motor", lambda: rows)

    def ask(self, title, work, make, *args):
        """a list that takes a while to be had"""
        got = {"rows": [{"text": "Abrindo…", "off": True}]}
        self.push(title, lambda: got["rows"])
        mine = self.lists[-1]

        def then(result, error):
            got["rows"] = [{"text": "Não abriu", "sub": error, "off": True}] if error else make(result)
            if self.lists and self.lists[-1] is mine:
                self.refill()
        self.engine.do(work, then, *args)

    def no_room(self, n, k, motor, bank):
        """why a sound of this bank cannot be on the page"""
        new = data.board({"motor": motor, "banco": bank})
        if not new:
            return None
        page = data.copy_of(self.here)
        q = page["quadros"][n]
        if q and k is not None:
            q["sons"].pop(k)
        there = data.boards(page)
        if new in there or len(there) < 2:
            return None
        return "a página já usa as placas %s, e o XV-3080 só tem 2 lugares" % " e ".join("SRX-%02d" % b for b in there)

    def choose_bank(self, n, k, how, motor):
        def make(banks):
            rows = []
            for name, info in banks:
                if info is None:
                    rows.append({"text": name, "off": True, "sub": "pasta"})
                    continue
                why = self.no_room(n, k, motor, name)
                rows.append({"text": name, "sub": why, "off": bool(why),
                             "do": (lambda w=why: self.say("Não cabe outra placa SRX", w, secs=6)) if why else
                             lambda b=name, i=info: self.choose_preset(n, k, how, motor, b, i)})
            return rows or [{"text": "Não há bancos", "off": True}]
        self.ask(data.engine_name(motor) + ": banco", self.engine.banks, make, motor)

    def choose_preset(self, n, k, how, motor, bank, info):
        def make(presets):
            return [{"text": p[0], "do": lambda p=p: self.put(n, k, how, self.engine.sound(motor, bank, info, p))}
                    for p in presets] or [{"text": "Não há timbres", "off": True}]
        self.ask(bank, self.engine.presets, make, motor, info)

    def put(self, n, k, how, sound):
        pads = self.here["quadros"]
        q = pads[n]
        if not q:
            pads[n] = {"nome": sound["timbre"], "tipo": "som", "volume": 100, "transp": 0, "sons": [sound]}
        elif k is None:
            q["sons"].append(sound)
            q["tipo"] = how
            if how == "split":
                cuts = q.setdefault("divisoes", [])
                cuts.append(min(127, cuts[-1] + 12) if cuts else 60)
        else:
            old = q["sons"][k]
            sound["volume"], sound["transp"] = old["volume"], old["transp"]
            if q["nome"] == old["timbre"]:
                q["nome"] = sound["timbre"]
            q["sons"][k] = sound
        self.lists = []
        self.touched(n)
        self.pad_list(n)
        self.say("Som escolhido: " + sound["timbre"], "", GREEN)

    # ------------------------------------------------------------ banks and pages

    def bank_list(self):
        def rows():
            out = [{"text": b["nome"], "sub": "%d página%s" % (len(b["paginas"]), "" if len(b["paginas"]) == 1 else "s"),
                    "tags": ["ABERTO"] if k == self.bank else [], "do": lambda k=k: self.open_bank(k)} for k, b in enumerate(self.banks)]
            if self.editing:
                now = self.banks[self.bank]
                out += [{"text": "Páginas do banco " + now["nome"], "sub": "criar, renomear, apagar, mudar a ordem", "do": self.page_list},
                        {"text": "+ Novo banco", "do": lambda: self.write(self.new_bank, "", 24)},
                        {"text": "Renomear o banco " + now["nome"], "do": lambda: self.write(lambda t: now.update(nome=t), now["nome"], 24)},
                        {"text": "Apagar o banco " + now["nome"], "colour": "#ff8a80", "do": self.ask_bank_away}]
            else:
                out.append({"text": "Fechar o Setlist", "sub": "volta o que estava aberto antes dele", "do": self.before})
            return out
        self.push("Bancos", rows, "toque um banco para abrir" + ("; o que mudar aqui só fica em Salvar" if self.editing else ""))

    def open_bank(self, k):
        if k != self.bank:
            self.go(k, 0)
        self.refill() if self.editing else self.pop(True)

    def new_bank(self, name):
        self.banks.append({"nome": name, "paginas": [data.empty_page("Página 1")]})
        self.go(len(self.banks) - 1, 0)

    def ask_bank_away(self):
        b = self.banks[self.bank]
        if len(self.banks) == 1:
            self.say("É o único banco", "crie outro antes de apagar este")
            return
        self.sure("Apagar o banco \"%s\" e as %d páginas dele?" % (b["nome"], len(b["paginas"])), "Sim, apagar", self.bank_away)

    def bank_away(self):
        self.banks.pop(self.bank)
        self.go(max(0, self.bank - 1), 0)
        self.refill()

    def page_list(self):
        def rows():
            pages = self.pages
            out = [{"text": "%d. %s" % (k + 1, p["nome"]), "sub": "%d sons" % sum(1 for q in p["quadros"] if q),
                    "tags": ["ABERTA"] if k == self.page else [], "do": lambda k=k: self.open_page(k)} for k, p in enumerate(pages)]
            if self.editing:
                now = self.here
                out += [{"text": "+ Nova página", "do": lambda: self.write(self.new_page, "", 30)},
                        {"text": "Renomear a página " + now["nome"], "do": lambda: self.write(lambda t: now.update(nome=t), now["nome"], 30)},
                        {"text": "Pôr %s uma antes" % now["nome"], "off": self.page == 0, "do": lambda: self.order(-1)},
                        {"text": "Pôr %s uma depois" % now["nome"], "off": self.page == len(pages) - 1, "do": lambda: self.order(1)},
                        {"text": "Apagar a página " + now["nome"], "colour": "#ff8a80", "do": self.ask_page_away}]
            return out
        self.push("Páginas do banco " + self.banks[self.bank]["nome"], rows,
                  "toque uma página para abrir" + ("; o que mudar aqui só fica em Salvar" if self.editing else ""))

    def open_page(self, k):
        if k != self.page:
            self.go(self.bank, k)
        self.refill() if self.editing else self.pop(True)

    def new_page(self, name):
        self.pages.insert(self.page + 1, data.empty_page(name))
        self.go(self.bank, self.page + 1)

    def order(self, by):
        pages, k = self.pages, self.page
        if 0 <= k + by < len(pages):
            pages[k], pages[k + by] = pages[k + by], pages[k]
            self.page = k + by
        self.refill()

    def ask_page_away(self):
        if len(self.pages) == 1:
            self.say("É a única página do banco", "crie outra antes de apagar esta")
            return
        self.sure("Apagar a página \"%s\"?" % self.here["nome"], "Sim, apagar", self.page_away)

    def page_away(self):
        self.pages.pop(self.page)
        self.go(self.bank, max(0, self.page - 1))
        self.refill()

    def before(self):
        self.lists = []

        def then(result, error):
            self.loaded = None
            if error:
                self.say("Não voltou", error, RED, 8)
            else:
                self.zyngui.show_screen_reset("root")
        self.engine.do(self.engine.restore_before, then)
