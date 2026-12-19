# Draws FruitSlice's home icon: an original drawing of a pizza slice on a dark red tile. Not Domino's mark.
# python3 make_icon.py icon.png
import math, sys
from PIL import Image, ImageDraw, ImageFilter
S = 1024
img = Image.new('RGB', (S, S)); px = img.load()
top, bot = (150, 34, 30), (58, 10, 14)
for y in range(S):
    t = y / (S - 1); c = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3))
    for x in range(S): px[x, y] = c
img = img.convert('RGBA')

# the slice: its tip at the bottom, the crust an arc across the top
TIP = (512, 880); R = 700; A0, A1 = 244, 296           # degrees, from the tip (0 = right, clockwise in image space)
def arc(r, a0=A0, a1=A1, n=60): return [(TIP[0] + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), TIP[1] + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]
shadow = Image.new('RGBA', (S, S), (0, 0, 0, 0)); ImageDraw.Draw(shadow).polygon([(TIP[0] + 14, TIP[1] + 24)] + [(x + 14, y + 24) for x, y in arc(R)], fill=(0, 0, 0, 120))
img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(22)))
d = ImageDraw.Draw(img)
d.polygon([TIP] + arc(R), fill=(214, 150, 74, 255))                   # crust
d.polygon([TIP] + arc(R - 70, A0 + 1.2, A1 - 1.2), fill=(250, 206, 96, 255))   # cheese
d.line(arc(R - 70, A0 + 1.2, A1 - 1.2), fill=(226, 112, 52, 255), width=14)    # a line of sauce under the crust
# pepperoni
for cx, cy, r in ((430, 380, 62), (590, 420, 58), (500, 560, 54), (560, 300, 40), (520, 700, 40)):
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(196, 44, 38, 255))
    d.ellipse((cx - r * 0.55, cy - r * 0.6, cx - r * 0.1, cy - r * 0.15), fill=(226, 84, 70, 255))
# a few green flecks
for cx, cy, a in ((380, 300, 20), (640, 330, 110), (460, 470, 70), (585, 540, 150), (500, 640, 35)):
    dx, dy = 18 * math.cos(math.radians(a)), 18 * math.sin(math.radians(a))
    d.line([(cx - dx, cy - dy), (cx + dx, cy + dy)], fill=(72, 150, 70, 255), width=12)
img.resize((512, 512), Image.LANCZOS).save(sys.argv[1] if len(sys.argv) > 1 else 'icon.png')
