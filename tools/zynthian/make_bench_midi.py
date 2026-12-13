#!/usr/bin/env python3
"""The songs scemu-bench plays: heavy0.mid to heavy3.mid (16 parts, for --perform: dense chords held by the pedal, so
that the machine runs out of voices), half.mid (the same parts with about half the voices), ramp.mid, light.mid (one patch, a few
notes) and changes.mid (a patch change every half second, under a held note).

Usage: make_bench_midi.py OUTPUT_DIR [--seconds 60]"""
import os
import struct
import sys

PPQ = 480
BEAT = 0.5      # seconds: 120 to the minute


def varlen(n):
    out = [n & 0x7f]
    n >>= 7
    while n:
        out.insert(0, (n & 0x7f) | 0x80)
        n >>= 7
    return bytes(out)


class Song:
    def __init__(self):
        self.events = []

    def at(self, seconds, data):
        self.events.append((int(round(seconds / BEAT * PPQ)), len(self.events), data))

    def cc(self, seconds, channel, number, value):
        self.at(seconds, bytes([0xb0 | channel, number, value]))

    def patch(self, seconds, channel, msb, lsb, program):
        self.cc(seconds, channel, 0, msb)
        self.cc(seconds, channel, 32, lsb)
        self.at(seconds, bytes([0xc0 | channel, program]))

    def note(self, seconds, length, channel, key, velocity):
        self.at(seconds, bytes([0x90 | channel, key, velocity]))
        self.at(seconds + length, bytes([0x80 | channel, key, 64]))

    def save(self, path):
        track, last = b'', 0
        for tick, _, data in sorted(self.events):
            track += varlen(tick - last) + data
            last = tick
        track += b'\x00\xff\x2f\x00'
        with open(path, 'wb') as f:
            f.write(b'MThd' + struct.pack('>IHHH', 6, 0, 1, PPQ) + b'MTrk' + struct.pack('>I', len(track)) + track)


CHORDS = [(0, 4, 7, 11, 14), (9, 12, 16, 19, 23), (2, 5, 9, 12, 16), (7, 11, 14, 17, 21)]


def heavy(seconds, seed=0, notes=5, pedal=True):
    s = Song()
    for ch in range(16):
        t = 0.8 + ch * 0.05
        if ch == 9:
            s.patch(t, ch, 86, 64, 0)                       # a preset rhythm set
        else:
            s.patch(t, ch, 87, 64 + (ch + seed) % 6, (ch * 23 + 5 + seed * 37) % 128)     # presets A to F
        s.cc(t, ch, 7, 90)
        s.cc(t, ch, 91, 100)
        s.cc(t, ch, 93, 80)
        s.cc(t, ch, 64, 127)
    bar, t = 0, 2.5
    while t < seconds - 1:
        chord = CHORDS[bar % len(CHORDS)]
        for ch in range(16):
            if ch == 9:
                for k in range(16):
                    for key in ((36, 42) if k % 4 == 0 else (38, 46) if k % 4 == 2 else (42,)):
                        s.note(t + k * BEAT / 4, 0.1, ch, key, 100)
                continue
            s.cc(t, ch, 64, 0)
            if pedal:
                s.cc(t + 0.02, ch, 64, 127)
            base = 36 + 12 * (ch % 4)
            for half in range(2):
                for key in chord[:notes]:
                    s.note(t + 0.03 + half * 2 * BEAT + ch * 0.004, 1.8 * BEAT, ch, base + key, 70 + (ch * 7 + key) % 50)
            for k in range(8):                              # the wheel, and the cutoff where the patch takes it
                s.cc(t + k * BEAT / 2, ch, 1, (k * 16 + ch * 5) % 128)
        t += 4 * BEAT
        bar += 1
    return s


def ramp(seconds):
    """held notes added one by one over the parts, then all let go, again and again: every number of voices"""
    s = Song()
    for ch in range(16):
        if ch != 9:
            s.patch(0.8 + ch * 0.05, ch, 87, 64 + ch % 6, (ch * 23 + 5) % 128)
    t = 2.5
    while t < seconds - 11:
        for k in range(60):
            ch = (k * 7) % 15
            s.note(t + k * 0.15, 10 - k * 0.15, ch + (ch >= 9), 40 + (k * 5) % 40, 90)
        t += 11
    return s


def light(seconds):
    s = Song()
    s.patch(0.8, 0, 87, 64, 0)
    t, k = 2.5, 0
    while t < seconds - 1:
        for key in CHORDS[(k // 4) % 4][:3] if k % 4 == 0 else (CHORDS[(k // 4) % 4][k % 4] + 12,):
            s.note(t, 0.9 * BEAT, 0, 48 + key, 90)
        t += BEAT
        k += 1
    return s


def changes(seconds):
    """a note held over every change: the new patch's effects are written while it sounds"""
    s = Song()
    t, k = 0.8, 0
    while t < seconds - 1:
        s.patch(t, 0, 87, 64 + k % 6, (k * 37 + 3) % 128)
        s.note(t + 0.25, BEAT, 0, 60, 100)
        t += BEAT
        k += 1
    return s


def main():
    out = sys.argv[1]
    seconds = float(sys.argv[sys.argv.index('--seconds') + 1]) if '--seconds' in sys.argv else 60.0
    os.makedirs(out, exist_ok=True)
    for seed in range(4):                                   # four sets of patches
        heavy(seconds, seed).save(os.path.join(out, 'heavy%d.mid' % seed))
    heavy(seconds, 0, 1, False).save(os.path.join(out, 'half.mid'))
    ramp(seconds).save(os.path.join(out, 'ramp.mid'))
    light(seconds).save(os.path.join(out, 'light.mid'))
    changes(seconds).save(os.path.join(out, 'changes.mid'))


if __name__ == '__main__':
    main()
