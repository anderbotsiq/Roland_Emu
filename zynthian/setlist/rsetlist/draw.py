"""draw.py: the Setlist's pictures, by Pillow, measured as a browser measures the approved simulation.

Everything is put on one 800x480 picture (other sizes by a scale).  Text is drawn six times too large, with no hinting
to speak of, and brought down to its size at the fraction of a pixel it falls on; each is made once and kept."""
import math
import os
import re
from functools import lru_cache

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
SS = 6
AUDIOWIDE = "/usr/share/fonts/truetype/Audiowide/Audiowide-Regular.ttf"
INTER = HERE + "/fonts/Inter.ttf"
SYMBOLS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
# ascent and descent, in ems: what a browser makes a line of, each rounded to a pixel
METRICS = {"inter": (0.96875, 0.2412), "audiowide": (0.990, 0.286)}

FULLER = [int(round(255 * (n / 255) ** 0.65)) for n in range(256)]


@lru_cache(None)
def _font(face, size, weight):
    if face == "inter":
        f = ImageFont.truetype(INTER, size)
        f.set_variation_by_axes([14, weight])
        return f
    return ImageFont.truetype(AUDIOWIDE if face == "audiowide" else SYMBOLS, size)


def _pieces(text, face):
    """what Inter and Audiowide have not is drawn by DejaVu"""
    out = []
    for c in text:
        f = "symbols" if c in "♩♪▲▼▸◂✓" else ("inter" if face == "audiowide" and c in "·—…" else face)
        if out and out[-1][1] == f:
            out[-1][0] += c
        else:
            out.append([c, f])
    return out


class Pen:
    def __init__(self, scale=1.0):
        self.scale = scale

    def n(self, v):
        return int(math.floor(v * self.scale + 0.5))

    @lru_cache(4000)
    def width(self, text, size, weight=400, face="inter", spacing=0):
        """in the simulation's pixels"""
        w = 0
        for piece, f in _pieces(text, face):
            w += _font(f, size * SS, weight).getlength(piece) / SS + spacing * len(piece)
        return w

    @lru_cache(4000)
    def _mask(self, text, size, weight, face, spacing, part):
        k = SS * self.scale
        px = int(round(size * k))
        up = METRICS.get(face, METRICS["inter"])[0]
        wide = int(self.width(text, size, weight, face, spacing) * self.scale) + 4
        high = int(size * self.scale * 1.7) + 2
        big = Image.new("L", (wide * SS, high * SS), 0)
        d = ImageDraw.Draw(big)
        x = SS + part * SS / 4
        base = SS * int(math.ceil(size * self.scale * 1.15))
        for piece, f in _pieces(text, face):
            font = _font(f, px, weight)
            if spacing:
                for c in piece:
                    d.text((x, base), c, font=font, fill=255, anchor="ls")
                    x += font.getlength(c) + spacing * k
            else:
                d.text((x, base), piece, font=font, fill=255, anchor="ls")
                x += font.getlength(piece)
        # a browser's letters are a little fuller than their bare outlines
        return big.reduce(SS).point(FULLER), base // SS, up

    def line(self, size, face="inter"):
        """height of a line, as a browser has it"""
        a, d = METRICS[face]
        return round(a * size) + round(d * size)

    def cut(self, text, size, room, weight=400, face="inter"):
        if self.width(text, size, weight, face) <= room:
            return text
        lo, hi = 0, len(text)
        while lo < hi:
            m = (lo + hi + 1) // 2
            if self.width(text[:m].rstrip() + "…", size, weight, face) <= room:
                lo = m
            else:
                hi = m - 1
        return text[:lo].rstrip() + "…"

    def text(self, img, x, top, text, size, colour, weight=400, face="inter", spacing=0, room=None, align="l"):
        """top: of the line's box, as the browser places it; align l, c or r about x"""
        if room is not None:
            text = self.cut(text, size, room, weight, face)
        if not text:
            return 0
        w = self.width(text, size, weight, face, spacing)
        x -= w / 2 if align == "c" else w if align == "r" else 0
        X = x * self.scale
        whole = math.floor(X)
        mask, base, up = self._mask(text, size, weight, face, spacing, int((X - whole) * 4))
        y = self.n(top + round(up * size)) - base
        img.paste(colour, (whole - 1, y), mask)
        return w

    def box(self, img, x0, y0, x1, y1, fill, border=None, width=1, radius=0):
        """edges, in the simulation's pixels: each goes to the nearest one of the screen"""
        X0, Y0, X1, Y1 = self.n(x0), self.n(y0), self.n(x1), self.n(y1)
        if radius:
            img.paste(fill if fill else border, (X0, Y0), self._round(X1 - X0, Y1 - Y0, radius, 0 if fill else width))
            if fill and border:
                img.paste(border, (X0, Y0), self._round(X1 - X0, Y1 - Y0, radius, width))
            return
        d = ImageDraw.Draw(img)
        d.rectangle((X0, Y0, X1 - 1, Y1 - 1), fill=fill, outline=border, width=max(1, self.n(width)) if border else 0)

    @lru_cache(400)
    def _round(self, w, h, radius, hollow):
        k = SS
        big = Image.new("L", (w * k, h * k), 0)
        d = ImageDraw.Draw(big)
        d.rounded_rectangle((0, 0, w * k - 1, h * k - 1), radius * k * self.scale, fill=255)
        if hollow:
            b = int(hollow * k * self.scale)
            d.rounded_rectangle((b, b, w * k - 1 - b, h * k - 1 - b), max(0, radius * k * self.scale - b), fill=0)
        return big.reduce(k)

    def icon(self, img, x, y, size, name, colour):
        """a drawing of 24 by 24, brought to size"""
        X, Y = x * self.scale, y * self.scale
        mask = self._icon(name, size)
        img.paste(colour, (int(round(X)), int(round(Y))), mask)

    @lru_cache(100)
    def _icon(self, name, size):
        side = int(math.ceil(size * self.scale))
        k = 8
        big = Image.new("L", (side * k, side * k), 0)
        d = ImageDraw.Draw(big)
        s = size * self.scale * k / 24
        for path, stroke in ICONS[name]:
            for run in _flat(path):
                pts = [(px * s, py * s) for px, py in run]
                if not stroke:
                    d.polygon(pts, fill=255)
                    continue
                w = stroke * s
                d.line(pts, fill=255, width=int(round(w)), joint="curve")
                for px, py in pts:
                    d.ellipse((px - w / 2, py - w / 2, px + w / 2, py + w / 2), fill=255)
        return big.reduce(k)


ICONS = {
    "house": [("M3 11l9-7 9 7", 2), ("M5 10v10h14V10", 2)],
    "heart": [("M12 21s-7-4.5-9.5-9A5.5 5.5 0 0 1 12 6a5.5 5.5 0 0 1 9.5 6c-2.5 4.5-9.5 9-9.5 9z", 0)],
    "left": [("M15 6l-6 6 6 6", 2.5)],
    "right": [("M9 6l6 6-6 6", 2.5)],
    "up": [("M6 15l6-6 6 6", 2.5)],
    "down": [("M6 9l6 6 6-6", 2.5)],
    "close": [("M6 6l12 12", 2.5), ("M18 6l-12 12", 2.5)],
    "warning": [("M12 3L22 20H2z", 0)],
}


def _arc(p, r, large, sweep, q):
    """an SVG circle's arc from p to q, as points"""
    x0, y0, x1, y1 = *p, *q
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2
    half = math.hypot(dx, dy)
    r = max(r, half)
    f = math.sqrt(max(0, (r * r - half * half) / (half * half))) * (-1 if large == sweep else 1)
    cx, cy = f * dy + (x0 + x1) / 2, -f * dx + (y0 + y1) / 2
    a, b = math.atan2(y0 - cy, x0 - cx), math.atan2(y1 - cy, x1 - cx)
    if sweep and b < a:
        b += 2 * math.pi
    if not sweep and b > a:
        b -= 2 * math.pi
    return [(cx + r * math.cos(a + (b - a) * t / 24), cy + r * math.sin(a + (b - a) * t / 24)) for t in range(1, 25)]


@lru_cache(None)
def _flat(path):
    """the few commands these drawings use: M l v h V H L A a s c z"""
    runs, run, at, control = [], [], (0, 0), None
    for cmd, args in re.findall(r"([MLlVvHhAascz])([^MLlVvHhAascz]*)", path):
        v = [float(n) for n in re.findall(r"-?\d*\.?\d+", args)]
        if cmd == "M":
            if run:
                runs.append(run)
            at = (v[0], v[1])
            run = [at]
        elif cmd in "Ll":
            for k in range(0, len(v), 2):
                at = (v[k], v[k + 1]) if cmd == "L" else (at[0] + v[k], at[1] + v[k + 1])
                run.append(at)
        elif cmd in "VvHh":
            at = {"V": (at[0], v[0]), "v": (at[0], at[1] + v[0]), "H": (v[0], at[1]), "h": (at[0] + v[0], at[1])}[cmd]
            run.append(at)
        elif cmd in "Aa":
            to = (v[5], v[6]) if cmd == "A" else (at[0] + v[5], at[1] + v[6])
            run += _arc(at, v[0], int(v[3]), int(v[4]), to)
            at = to
        elif cmd in "sc":
            if cmd == "s":
                c0 = (2 * at[0] - control[0], 2 * at[1] - control[1]) if control else at
                v = [0, 0] + v
            else:
                c0 = (at[0] + v[0], at[1] + v[1])
            c1, to = (at[0] + v[2], at[1] + v[3]), (at[0] + v[4], at[1] + v[5])
            for n in range(1, 25):
                t = n / 24
                a, b, c, e = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t * t, t ** 3
                run.append(tuple(a * at[i] + b * c0[i] + c * c1[i] + e * to[i] for i in (0, 1)))
            at, control = to, c1
            continue
        control = None
    runs.append(run)
    return runs
