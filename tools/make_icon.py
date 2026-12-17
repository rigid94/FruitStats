# python3 tools/make_icon.py: icon.png, FruitStats' home icon (our own drawing: a gauge)
import math, os
from PIL import Image, ImageDraw
S = 1024; im = Image.new('RGB', (S, S)); d = ImageDraw.Draw(im)
for y in range(S): d.line([(0, y), (S, y)], fill=tuple(int(a + (b - a) * y / S) for a, b in zip((34, 44, 72), (12, 15, 26))))
box = (172, 222, 852, 902); cx, cy = 512, 562
stops = [(76, 157, 255), (126, 200, 80), (255, 190, 60), (232, 72, 72)]
for i in range(240):
    t = i / 239 * 3; k = min(2, int(t)); f = t - k; c = tuple(int(a + (b - a) * f) for a, b in zip(stops[k], stops[k + 1]))
    d.arc(box, 150 + i, 152 + i, fill=c, width=84)
a = math.radians(150 + 168); p = lambda r, o=0: (cx + r * math.cos(a) + o * math.sin(a), cy + r * math.sin(a) - o * math.cos(a))
d.polygon([p(0, 34), p(250, 8), p(250, -8), p(0, -34)], fill=(255, 255, 255)); d.ellipse((cx - 58, cy - 58, cx + 58, cy + 58), fill=(255, 255, 255))
im.resize((256, 256), Image.LANCZOS).save(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'icon.png'))
