"""look.py: the Setlist's screen as it looks, and where its buttons are: nothing here knows the Zynthian.

The measures are the approved simulation's (an 800x480 page): change one here and the screen is no longer it."""
from PIL import Image

from .draw import Pen

BG, BAR, LINE = "#1c2027", "#0b0d10", "#2f6fd6"
GREY, LIGHT, WHITE, INK = "#9aa6b5", "#c9d1dc", "#ffffff", "#0b0d10"
BUTTON, EDGE, FIELD = "#333944", "#3b4250", "#2a2f38"
GREEN, AMBER, ACCENT, RED = "#3ccf4e", "#f5c451", "#6ec6ff", "#e0564f"
TAGS = {"XV": "#f29e4c", "JV": "#7ee081", "SF2": "#c9a0ff", "SFZ": "#5fd3c6", "CAMADA": "#ffd166", "SPLIT": "#9cc7ff"}
# other engines: the same lightness, other hues, each always its own
OTHERS = ("#f7a1b5", "#a5e3f0", "#d5e07e", "#e8b98a", "#b4b9ff", "#8fe0b0", "#f0a8e0", "#d9c9a8")


def tag_colour(tag):
    return TAGS.get(tag) or OTHERS[sum(ord(c) * (k + 1) for k, c in enumerate(tag)) % len(OTHERS)]


class Look:
    def __init__(self, width=800, height=480):
        self.scale = min(width / 800, height / 480)
        self.size = (width, height)
        self.left = int((width - 800 * self.scale) / 2)
        self.pen = Pen(self.scale)
        self.spots = []

    def spot(self, x, y, w, h, what, *more):
        self.spots.append((x, y, x + w, y + h, (what, *more)))

    def hit(self, px, py):
        """what is under a finger; the last drawn is on top"""
        x, y = (px - self.left) / self.scale, py / self.scale
        for x0, y0, x1, y1, what in reversed(self.spots):
            if x0 <= x < x1 and y0 <= y < y1:
                return what
        return None

    def new(self):
        self.spots = []
        return Image.new("RGB", (int(800 * self.scale + .5), int(480 * self.scale + .5)), BG)

    # ------------------------------------------------------------ the bar on top

    def top(self, img, v):
        p = self.pen
        p.box(img, 0, 0, 800, 36, BAR)
        p.box(img, 0, 36, 800, 38, LINE)
        p.icon(img, 12, 8, 20, "house", LIGHT)
        self.spot(0, 0, 118, 38, "house")
        p.text(img, 44, 7, "Setlist", 17, WHITE, face="audiowide", spacing=.5)
        x = 122.63
        if v.get("editing"):
            w = p.width("EDITANDO", 11, 700) + 12
            p.box(img, x, 10, x + w, 26, TAGS["CAMADA"], radius=2)
            p.text(img, x + 6, 11, "EDITANDO", 11, INK, 700)
            x += w + 12
        tempo = "♩ %s" % v["tempo"]
        w = p.width(tempo, 13)
        p.text(img, x, 10, "%s · %s" % (v["bank"], v["page"]), 13, GREY, room=704 - w - x)
        p.text(img, 716.72 - w, 10, tempo, 13, LIGHT)
        p.box(img, 728.72, 7.5, 758, 28.5, None, "#4a5263", 1, 3)
        p.text(img, 735.72, 10.5, "FX", 12, LIGHT)
        p.icon(img, 770, 9, 18, v.get("heart_icon", "heart"), v.get("heart", GREEN))

    # ------------------------------------------------------------ the page

    def button(self, img, x, y, w, h, label, what=None, *more, size=13, fill=BUTTON, border=EDGE, colour=WHITE, weight=400):
        p = self.pen
        p.box(img, x, y, x + w, y + h, fill, border)
        if label in ("left", "right", "up", "down", "close"):
            p.icon(img, x + (w - 18) / 2, y + (h - 18) / 2, 18, label, colour)
        else:
            p.text(img, x + w / 2, y + (h - p.line(size)) / 2, label, size, colour, weight, align="c", room=w - 8)
        if what:
            self.spot(x, y, w, h, what, *more)

    def selectors(self, img, v):
        p = self.pen
        lit = "#6ec6ff" if v.get("editing") else EDGE
        p.box(img, 8, 45, 220, 85, FIELD, lit)
        p.text(img, 19, 49.5, "Banco", 10, GREY)
        p.text(img, 19, 61.5, v["bank"], 15, WHITE, 600, room=190)
        self.spot(8, 45, 212, 40, "banks")
        self.button(img, 226, 45, 44, 40, "left", "page", -1)
        p.box(img, 276, 45, 666, 85, BAR, lit)
        p.text(img, 287, 49.5, "Página %d de %d" % (v["number"], v["pages"]), 10, GREY)
        p.text(img, 287, 61.5, v["page"], 15, WHITE, 600, room=368)
        self.spot(276, 45, 390, 40, "pages")
        self.button(img, 672, 45, 44, 40, "right", "page", 1)
        if v.get("editing"):
            self.button(img, 722, 45, 70, 40, "Editando", "nothing", fill=LINE, border="#9cc7ff")
        else:
            self.button(img, 722, 45, 70, 40, "Editar", "edit")

    def tags(self, img, right, top, tags, size, high, pad, gap=4):
        p = self.pen
        wide = [p.width(t, size, 700) + 2 * pad for t in tags]
        x = right - sum(wide) - gap * (len(tags) - 1)
        for t, w in zip(tags, wide):
            p.box(img, x, top, x + w, top + high, tag_colour(t), radius=2)
            p.text(img, x + pad, top + (high - p.line(size)) / 2, t, size, INK, 700)
            x += w + gap

    def pads(self, img, v):
        p = self.pen
        for n, pad in enumerate(v["pads"]):
            x, y = 8 + 197.5 * (n % 4), 91 + 72 * (n // 4)
            on = pad and n == v["selected"]
            moving = n == v.get("moving")
            fill, border = ("#4a5466", WHITE) if on else ("#353b47", "#2b303a") if pad else ("#23272f", "#2b303a")
            if moving:
                border = TAGS["CAMADA"]
            elif n == v.get("cursor"):
                border = "#9cc7ff"
            p.box(img, x, y, x + 191.5, y + 66, fill, border, 2)
            self.spot(x - 3, y - 3, 197.5, 72, "pad", n)
            if not pad:
                p.text(img, x + 10, y + 7, "+ vazio", 14, "#6f7987", 700)
                p.text(img, x + 10, y + 26, "toque para pôr um som" if v.get("editing") else "toque em Editar", 11, "#b8c0cc")
                continue
            p.text(img, x + 10, y + 7, pad["name"], 14, WHITE, 700, room=171.5)
            p.text(img, x + 10, y + 26, pad["from"], 11, "#b8c0cc", room=171.5)
            self.tags(img, x + 181.5, y + 47, pad["tags"], 9, 13, 4)

    # ------------------------------------------------------------ the bar below

    def bottom(self, img, v):
        p = self.pen
        p.box(img, 0, 397, 800, 480, "#11151b")
        p.box(img, 0, 397, 800, 398, "#2f3540")
        if v.get("editing"):
            self.button(img, 12, 422, 150, 34, "Bancos e páginas", "banks", size=12, weight=600)
            self.button(img, 638, 404, 150, 34, "Salvar", "save", size=13, weight=600, fill="#24703a", border=GREEN)
            self.button(img, 638, 442, 150, 32, "Cancelar", "cancel", size=13, weight=600)
        elif v.get("still"):
            p.text(img, 12, 433, "Ainda soando: " + v["still"], 10, AMBER, room=150)
        cur = v["pads"][v["selected"]] if v["pads"] else None
        big, small, colour, room = (cur["name"], cur["from"], ACCENT, 452) if cur else ("—", "", ACCENT, 452)
        if v.get("notice"):
            big, small = v["notice"]
            colour = v.get("notice_colour", ACCENT)
        name = p.cut(big, 30, room, face="audiowide")
        p.text(img, 400, 410.5, name, 30, colour, face="audiowide", align="c")
        p.text(img, 400, 449.5, small, 14, LIGHT, align="c", room=room)
        if v.get("busy") is not None:
            p.box(img, 250, 471, 550, 474, "#2a2f38")
            p.box(img, 250, 471, 250 + 300 * max(.02, min(1, v["busy"])), 474, ACCENT)
        if not v.get("editing"):
            if cur and not v.get("notice"):
                self.tags(img, 788, 422, cur["tags"], 11, 16, 6)
            p.text(img, 788, 442, "Troca sem corte", 11, GREEN, 600, align="r")

    def main(self, v):
        img = self.new()
        self.top(img, v)
        self.selectors(img, v)
        self.pads(img, v)
        self.bottom(img, v)
        return img

    # ------------------------------------------------------------ the lists of the edit mode

    ROW, TOP, BOTTOM = 46, 85, 480

    def list(self, v, title, rows, scroll, note=""):
        """rows: dicts of text, sub, tags, what, and for a value: value, less, more; scroll in the simulation's pixels"""
        img = self.new()
        p = self.pen
        self.spots = []
        y = self.TOP - scroll
        long = self.ROW * len(rows) > self.BOTTOM - self.TOP
        right = 744 if long else 792
        for k, r in enumerate(rows):
            if y > self.BOTTOM:
                break
            if y + self.ROW > self.TOP:
                self.row(img, r, k, y, right)
            y += self.ROW
        if long:
            p.box(img, 744, self.TOP, 800, self.BOTTOM, BG)
            self.spot(744, self.TOP, 56, self.BOTTOM - self.TOP, "nothing")
            self.button(img, 750, 91, 42, 110, "up", "scroll", -1)
            self.button(img, 750, 364, 42, 110, "down", "scroll", 1)
            all_, seen = self.ROW * len(rows), self.BOTTOM - self.TOP
            a, h = 207 + 151 * scroll / all_, max(8, 151 * seen / all_)
            p.box(img, 768, 207, 774, 358, FIELD)
            p.box(img, 768, a, 774, min(358, a + h), LIGHT)
        p.box(img, 0, 38, 800, self.TOP, BG)
        self.button(img, 8, 43, 92, 36, "Voltar", "back", weight=600)
        p.text(img, 112, 45, title, 15, WHITE, 600, room=670)
        p.text(img, 112, 64, note, 11, GREY, room=670)
        self.spots = [(x0, max(y0, self.TOP), x1, y1, what) for x0, y0, x1, y1, what in self.spots if y1 > self.TOP]
        self.spot(0, 38, 104, 45, "back")
        self.top(img, v)
        return img

    def row(self, img, r, k, y, right):
        p = self.pen
        on = r.get("on")
        off = r.get("off")
        p.box(img, 8, y + 3, right, y + self.ROW, "#4a5466" if on else "#23272f" if off else "#353b47", WHITE if on else "#2b303a")
        colour = r.get("colour") or ("#6f7987" if off else WHITE)
        two = bool(r.get("sub"))
        room = right - 8 - 24
        value = r.get("value")
        if value is not None:
            room -= 270
            self.button(img, right - 240, y + 5, 64, self.ROW - 7, "−", "less", k, size=22)
            p.text(img, right - 120, y + 3 + (self.ROW - 3 - p.line(16)) / 2, value, 16, WHITE, 600, align="c", room=100)
            self.button(img, right - 68, y + 5, 64, self.ROW - 7, "+", "more", k, size=22)
        tags = r.get("tags") or []
        if tags:
            self.tags(img, right - 10, y + 18, tags, 9, 13, 4)
            room -= sum(p.width(t, 9, 700) + 12 for t in tags) + 8
        p.text(img, 20, y + (7 if two else 15), r["text"], 14, colour, 600, room=room)
        if two:
            p.text(img, 20, y + 26, r["sub"], 11, "#6f7987" if off else "#b8c0cc", room=room)
        if value is None:
            self.spots.append((8, max(y, self.TOP), right, y + self.ROW, ("row", k)))
