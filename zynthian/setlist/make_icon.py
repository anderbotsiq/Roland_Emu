"""make_icon.py: the Main Menu's button for the Setlist, in the manner of the Zynthian's own icons (white on nothing)."""
import sys

from PIL import Image, ImageDraw

K = 9
big = Image.new("L", (200 * K, 200 * K), 0)
d = ImageDraw.Draw(big)
for n in range(9):
    x, y = 31 + 48 * (n % 3), 31 + 48 * (n // 3)
    box = [v * K for v in (x, y, x + 42, y + 42)]
    d.rounded_rectangle(box, 7 * K, fill=255)
    if n != 4:
        d.rounded_rectangle([box[0] + 6 * K, box[1] + 6 * K, box[2] - 6 * K, box[3] - 6 * K], 3 * K, fill=0)
img = Image.new("RGBA", (300, 300), "#ffffff")
img.putalpha(big.resize((300, 300), Image.LANCZOS))
img.save(sys.argv[1])
