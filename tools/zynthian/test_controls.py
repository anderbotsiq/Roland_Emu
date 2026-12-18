#!/usr/bin/env python3
"""Every control of the XV-3080's LV2 plugin proven by what it does to the sound, in both modes.

test_controls.py BUNDLE DATA [--wav DIR]     BUNDLE with roland-xv3080.so, DATA as the plugin has it (its nvram.bin is
written: give it a copy)

The library is run without a host, faster than real time.  Each case chooses the patch again with every control at its
neutral, moves one port, plays a phrase and measures level, balance, brightness, the attack, what is left after the keys
and the pitch; "neutro" is the same phrase with nothing moved, three times, so that what the patch varies by itself is
seen beside it.  The analog simulation is not here: it is off the Zynthian's screen, as it changes next to nothing
(docs/zynthian.md).  Exit 1 where a control does not do what it is for.  Needs numpy."""
import ctypes as C
import os
import struct
import sys
import time
import numpy as np

URI = b'https://github.com/anderbotsiq/roland-emu#xv3080'
RATE, BLOCK = 48000, 256
# the ports in the order roland-xv3080.ttl numbers them: the controls, then MIDI in and the two outputs
NAMES = ('modo', 'analog', 'volume_master', 'volume', 'pan', 'reverb', 'chorus', 'cutoff', 'resonance', 'attack', 'release',
         'modulation', 'portamento', 'portamento_time', 'bend_range', 'panic', 'bank_msb', 'bank_lsb', 'program', 'painel',
         'events', 'l', 'r')
NEUTRAL = dict(modo=0, analog=1, volume_master=64, volume=100, pan=0, reverb=127, chorus=127, cutoff=0, resonance=0, attack=0,
               release=0, modulation=0, portamento=0, portamento_time=20, bend_range=2, panic=0, bank_msb=0, bank_lsb=0, program=-1, painel=0)


class Descriptor(C.Structure):
    _fields_ = [('uri', C.c_char_p),
                ('instantiate', C.CFUNCTYPE(C.c_void_p, C.c_void_p, C.c_double, C.c_char_p, C.c_void_p)),
                ('connect_port', C.CFUNCTYPE(None, C.c_void_p, C.c_uint32, C.c_void_p)),
                ('activate', C.c_void_p),
                ('run', C.CFUNCTYPE(None, C.c_void_p, C.c_uint32)),
                ('deactivate', C.c_void_p),
                ('cleanup', C.CFUNCTYPE(None, C.c_void_p)),
                ('extension_data', C.c_void_p)]


class Map(C.Structure):
    _fields_ = [('handle', C.c_void_p), ('map', C.CFUNCTYPE(C.c_uint32, C.c_void_p, C.c_char_p))]


class Feature(C.Structure):
    _fields_ = [('uri', C.c_char_p), ('data', C.c_void_p)]


class Plugin:
    def __init__(self, bundle):
        self.urids = {}
        self.lib = C.CDLL(bundle + '/roland-xv3080.so')
        self.lib.lv2_descriptor.restype = C.POINTER(Descriptor)
        self.d = self.lib.lv2_descriptor(0).contents
        self.map = Map(None, Map._fields_[1][1](lambda h, u: self.urids.setdefault(u, len(self.urids) + 1)))
        feature = Feature(b'http://lv2plug.in/ns/ext/urid#map', C.cast(C.pointer(self.map), C.c_void_p))
        self.features = (C.POINTER(Feature) * 2)(C.pointer(feature), None)
        self.keep = feature
        self.h = self.d.instantiate(None, RATE, bundle.encode(), C.cast(self.features, C.c_void_p))
        self.events = C.create_string_buffer(8192)
        self.audio = np.zeros((2, BLOCK), 'f4')
        self.port = {}
        self.d.connect_port(self.h, NAMES.index('events'), C.cast(self.events, C.c_void_p))
        for n in (0, 1):
            self.d.connect_port(self.h, NAMES.index('lr'[n]), self.audio[n].ctypes.data)
        for name in NEUTRAL:
            self.port[name] = C.c_float(NEUTRAL[name])
            self.d.connect_port(self.h, NAMES.index(name), C.cast(C.pointer(self.port[name]), C.c_void_p))
        self.midi = self.urids[b'http://lv2plug.in/ns/ext/midi#MidiEvent']
        self.due = []

    def set(self, **ports):
        for name, value in ports.items():
            self.port[name].value = value

    def send(self, *midi):
        self.due.append(bytes(midi))

    def run(self, seconds):
        out = []
        for _ in range(int(seconds * RATE / BLOCK + .5)):
            body = b''.join(struct.pack('<qII', 0, len(m), self.midi) + m.ljust((len(m) + 7) & ~7, b'\0') for m in self.due)
            self.due = []
            C.memmove(self.events, struct.pack('<IIII', 8 + len(body), 0, 0, 0) + body, 16 + len(body))
            self.d.run(self.h, BLOCK)
            out.append(self.audio.copy())
        return np.concatenate(out, 1)

    def ready(self):
        for _ in range(600):
            self.send(0x90, 60, 100)
            if np.abs(self.run(.1)).max() > 1e-5:
                self.send(0x80, 60, 0)
                return self.run(1)
            time.sleep(.1)
        sys.exit('the machine did not start')


def db(x):
    return 20 * np.log10(np.sqrt((x ** 2).mean()) + 1e-7)


def bright(x):
    m = x.sum(0)
    w = np.abs(np.fft.rfft(m * np.hanning(len(m))))
    return (w * np.fft.rfftfreq(len(m), 1 / RATE)).sum() / (w.sum() + 1e-12)


def pitch(x, at):
    w = x.sum(0)[int(at * RATE):int(at * RATE) + 4800]
    w = w - w.mean()
    r = np.correlate(w, w, 'full')[len(w) - 1:]
    top = r[30:1600].max()
    k = next(k for k in range(31, 1600) if r[k] > .85 * top and r[k] >= r[k - 1] and r[k] >= r[k + 1])
    return RATE / k


def main():
    bundle, data = sys.argv[1:3]
    wav = sys.argv[sys.argv.index('--wav') + 1] if '--wav' in sys.argv else None
    os.environ['ROLAND_XV_DIR'] = data
    p = Plugin(os.path.abspath(bundle))
    p.ready()
    failures = []
    where = ''

    def fresh(program, channel=0, **ports):
        """the patch as it was made, every control neutral; then the ports of the case"""
        p.run(.05)
        base = dict(NEUTRAL, **program)
        p.set(**dict(base, program=base['program'] ^ 1))
        p.run(.4)
        p.set(**base)
        p.run(.5)
        p.set(**ports)
        p.run(.15)

    def keys(program, notes=(48,), hold=1.2, tail=1.0, channel=0, **ports):
        fresh(program, channel, **ports)
        for n in notes:
            p.send(0x90 | channel, n, 100)
        a = p.run(hold)
        for n in notes:
            p.send(0x80 | channel, n, 64)
        x = np.concatenate((a, p.run(tail)), 1)
        p.run(1.5)
        return x

    def kept(name, x):
        if wav:
            import wave
            os.makedirs(wav, exist_ok=True)
            with wave.open('%s/%s-%s.wav' % (wav, where, name.replace(' ', '_')), 'wb') as f:
                f.setnchannels(2), f.setsampwidth(2), f.setframerate(RATE)
                f.writeframes((x.T.clip(-1, 1) * 32767).astype('<i2').tobytes())
        return x

    def seen(x, hold=1.2):
        n = int(hold * RATE)
        a, b = x[:, :n], x[:, n:]
        return dict(nivel=db(a), esq_dir=db(a[0]) - db(a[1]), brilho=bright(a), ataque=db(a[:, :4800]), cauda=db(b[:, 4800:]))

    def verdict(name, ok, text):
        print('  %-26s %s  %s' % (name, 'ok   ' if ok else 'FALHA', text), flush=True)
        if not ok:
            failures.append(where + ' ' + name)

    bases = {}

    def base_of(program):
        key = where + str(program)
        if key not in bases:
            bases[key] = seen(keys(program))
        return bases[key]

    def case(name, test, program, **ports):
        base = base_of(program)
        x = seen(kept(name, keys(program, **ports)))
        change = {k: x[k] - base[k] for k in x}
        verdict(name, test(change, base), ' '.join('%s %+.*f' % (k, 0 if k == 'brilho' else 1, v) for k, v in change.items()))

    def slide(name, program, channel, **ports):
        fresh(program, channel, **ports)
        p.send(0x90 | channel, 48, 100)
        p.run(.6)
        p.send(0x90 | channel, 72, 100)
        p.send(0x80 | channel, 48, 64)
        x = kept(name, p.run(1.2))
        p.send(0x80 | channel, 72, 64)
        p.run(1)
        return [pitch(x, t) for t in (.05, .25, 1.0)]

    def bent(name, program, channel, **ports):
        fresh(program, channel, **ports)
        p.send(0x90 | channel, 60, 100)
        a = p.run(.5)
        p.send(0xe0 | channel, 127, 127)
        b = kept(name, p.run(.6))
        p.send(0xe0 | channel, 0, 64)
        p.send(0x80 | channel, 60, 64)
        p.run(1)
        return 12 * np.log2(pitch(b, .3) / pitch(a, .3))

    def stopped(program, channel, press, times=1):
        fresh(program, channel)
        left = []
        for _ in range(times):
            p.send(0xb0 | channel, 64, 127)
            for n in (48, 55, 60):
                p.send(0x90 | channel, n, 110)
            p.run(.6)
            if press:
                p.set(panic=1)
            p.run(.8)
            left.append(db(p.run(.3)))
        for n in (48, 55, 60):
            p.send(0x80 | channel, n, 64)
        p.send(0xb0 | channel, 64, 0)
        p.run(1.5)
        return left

    patch = lambda msb, lsb, program, **k: dict(bank_msb=msb, bank_lsb=lsb, program=program, **k)
    # what a control does is the patch's matter too: one without a chorus hears nothing of it.  sound is plain, effect has
    # reverb, chorus and a modulation wheel at work, centred stands in the middle, closed has its filter low
    for where, sound, effect, centred, closed in (
            ('patch', patch(87, 64, 20), patch(87, 64, 90), patch(87, 64, 1), patch(87, 64, 20)),
            ('performance', patch(85, 64, 0, modo=1), patch(85, 0, 0, modo=1), patch(85, 64, 0, modo=1), patch(85, 64, 4, modo=1))):
        channel = 0
        print('%s: %s' % (where, sound))
        base = None
        for n in range(3):
            x = seen(kept('neutro%d' % n, keys(sound)))
            base = base or x
            print('  %-26s        %s' % ('neutro', ' '.join('%s %+.1f' % (k, v if n == 0 else v - base[k]) for k, v in x.items())))
        case('volume 40', lambda c, b: c['nivel'] < -6, sound, volume=40)
        case('volume 127', lambda c, b: c['nivel'] > 2, sound, volume=127)
        case('pan -64', lambda c, b: c['esq_dir'] > 4, centred, pan=-64)
        case('pan +63', lambda c, b: c['esq_dir'] < -4, centred, pan=63)
        case('cutoff -45', lambda c, b: c['brilho'] < -.1 * b['brilho'], sound, cutoff=-45)
        case('cutoff +45', lambda c, b: c['brilho'] > .05 * b['brilho'], closed, cutoff=45)
        case('resonance +55', lambda c, b: abs(c['brilho']) > .1 * b['brilho'] or abs(c['nivel']) > 2, sound, resonance=55)
        case('attack +45', lambda c, b: c['ataque'] < -6, sound, attack=45)
        case('release +50', lambda c, b: c['cauda'] > 6, sound, release=50)
        case('modulation 127', lambda c, b: abs(c['brilho']) > .02 * b['brilho'] or abs(c['nivel']) > 1, effect, modulation=127)
        a = slide('portamento desligado', sound, channel)
        b = slide('portamento 20', sound, channel, portamento=1)
        c = slide('portamento 70', sound, channel, portamento=1, portamento_time=70)
        verdict('portamento', a[0] > 1.8 * b[0] and b[2] > .9 * a[2], 'Hz em 0,05 0,25 1,0 s: desligado %s, ligado %s' % ([round(v) for v in a], [round(v) for v in b]))
        verdict('portamento_time 70', c[1] < .8 * b[1], 'Hz %s' % [round(v) for v in c])
        a, b = bent('bend 2', sound, channel), bent('bend 12', sound, channel, bend_range=12)
        verdict('bend_range 12', abs(a - 2) < .6 and abs(b - 12) < .6, 'semitons: %.1f com 2, %.1f com 12' % (a, b))
        a, b = stopped(sound, channel, False)[0], stopped(sound, channel, True, 2)
        verdict('panic (duas vezes)', max(b) < a - 15, 'dB com pedal e teclas: %.1f sem, %.1f e %.1f com' % (a, *b))
        # what is left after the keys with the notes cut short is the reverb alone, or nothing
        a, b = (seen(kept('reverb %d' % v, keys(effect, reverb=v, chorus=0, release=-64)))['cauda'] for v in (127, 0))
        verdict('reverb 0', b < a - 10, 'dB depois das teclas, notas curtas: %.1f com 127, %.1f com 0' % (a, b))
        case('chorus 0', lambda c, b: abs(c['nivel']) > 1 or abs(c['esq_dir']) > 1.5 or abs(c['brilho']) > .05 * b['brilho'], effect, chorus=0)
        case('volume_master 30', lambda c, b: c['nivel'] < -6, sound, volume_master=30)

    where = 'troca'
    print('trocas de timbre')
    other = patch(87, 64, 5)
    base = seen(keys(other))
    fresh(patch(87, 64, 20), 0, cutoff=-50)
    p.set(**other)
    p.run(.5)
    p.send(0x90, 48, 100)
    a = p.run(1.2)
    p.send(0x80, 48, 64)
    x = seen(np.concatenate((a, p.run(1)), 1))
    verdict('cutoff fica na troca', x['brilho'] < .9 * base['brilho'], 'brilho %.0f, sem o cutoff %.0f' % (x['brilho'], base['brilho']))
    p.set(**dict(NEUTRAL, **patch(86, 64, 0)))
    p.run(.6)
    p.send(0x90, 38, 110)
    verdict('ritmo', np.abs(p.run(.5)).max() > .01, 'caixa na nota 38')

    where = 'canais'
    print('canais numa performance')

    def heard(*channels):
        fresh(patch(85, 64, 1, modo=1))
        for c in channels:
            p.send(0x90 | c, 60, 110)
        x = p.run(.6)
        for c in channels:
            p.send(0x80 | c, 60, 64)
        p.run(1.5)
        return x
    one, two = db(heard(0)), db(heard(1))
    verdict('chain no canal 2', abs(one - two) < 3, 'dB: %.1f no canal 1, %.1f no canal 2' % (one, two))
    song = patch(85, 64, 0, modo=1)
    fresh(song)
    p.send(0x90, 60, 1), p.send(0x80, 60, 0), p.send(0x91, 60, 1), p.send(0x81, 60, 0)
    p.run(2)
    p.send(0x90, 60, 110)
    a = p.run(.5)
    p.send(0x80, 60, 0)
    p.run(2)
    p.send(0x99, 60, 110)
    b = p.run(.5)
    p.send(0x89, 60, 0)
    p.run(1)
    verdict('varios canais juntos', abs(bright(a) - bright(b)) > .1 * bright(a), 'brilho %.0f na parte 1, %.0f na 10' % (bright(a), bright(b)))
    p.d.cleanup(p.h)
    print('FALHAS: ' + ', '.join(failures) if failures else 'todos os controles agem')
    return bool(failures)


sys.exit(main())
