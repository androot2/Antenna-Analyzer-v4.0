import math, re
from PIL import Image, ImageDraw, ImageFont
raw = bytearray(open('mainimg.bmp', 'rb').read())
im = Image.open('mainimg.bmp'); rgb = im.convert('RGB'); px = rgb.load()
pal = [(raw[54 + 4*i + 2], raw[54 + 4*i + 1], raw[54 + 4*i]) for i in range(256)]
OFF, W, H = 0x436, 480, 272
tw, th, g = 87, 58, 6
X = lambda c: 10 + c*(tw + g); Y = lambda r: g + r*(th + g)
cx0, cy0 = X(4), Y(3)      # CONFIG tile (template)
tx0, ty0 = X(3), Y(3)      # empty tile -> FLIP SCREEN
CY, OR = (65, 188, 254), None
# orange from the TETRIS piece
from collections import Counter
oc = Counter(px[x, y] for x in range(X(1)+5, X(1)+tw-5) for y in range(Y(3)+5, Y(3)+38))
OR = max((c for c in oc if c[0] > 200 and c[2] < 90), key=lambda c: oc[c])
print('orange', OR)
out = rgb.copy(); o = out.load()
# 1) bottom part (separator line, label background) from CONFIG, label cleared
for yy in range(38, th):
    for xx in range(tw):
        o[tx0 + xx, ty0 + yy] = px[cx0 + xx, cy0 + yy]
for yy in range(44, 56):
    for xx in range(8, tw - 8):
        o[tx0 + xx, ty0 + yy] = px[cx0 + 8, cy0 + yy]
# 2) label
f = ImageFont.truetype('C:/Windows/Fonts/DejaVuSansCondensed-Bold.ttf', 10)
m = Image.new('L', (tw, th), 0); d = ImageDraw.Draw(m)
txt = 'FLIP SCREEN'; w = d.textlength(txt, font=f)
d.text(((tw - w)/2, 46), txt, font=f, fill=255, anchor='lt'); mp = m.load()
WH = (232, 241, 252)
for yy in range(40, th - 2):
    for xx in range(4, tw - 4):
        a = mp[xx, yy] / 255
        if a:
            b = o[tx0 + xx, ty0 + yy]
            o[tx0 + xx, ty0 + yy] = tuple(int(b[k]*(1-a) + WH[k]*a + .5) for k in range(3))
# 3) icon, drawn 4x and reduced (antialiasing)
S = 4; ix0, iy0, iw, ih = tx0 + 4, ty0 + 3, tw - 8, 36
big = out.crop((ix0, iy0, ix0 + iw, iy0 + ih)).resize((iw*S, ih*S), Image.NEAREST)
d = ImageDraw.Draw(big)
cx, cy = iw/2*S, (ih/2 + 0.5)*S
# screen
sw, sh = 30*S, 19*S
d.rounded_rectangle((cx - sw/2, cy - sh/2, cx + sw/2, cy + sh/2), radius=3*S, outline=CY, width=int(1.6*S))
for k, ln in enumerate((16, 11, 13)):   # content lines: shows which way is up
    yl = cy - sh/2 + (4.5 + 3.6*k)*S
    d.line((cx - sw/2 + 4.5*S, yl, cx - sw/2 + (4.5 + ln)*S, yl), fill=CY if k else OR, width=int(1.4*S))
# rotation arrows around the screen
R = 22*S
def arc(a0, a1, col):
    pts = [(cx + R*math.cos(math.radians(a)), cy + R*0.78*math.sin(math.radians(a))) for a in range(a0, a1 + 1, 2)]
    d.line(pts, fill=col, width=int(1.8*S), joint='curve')
    # arrow head at the end, along the tangent
    a = math.radians(a1); ex, ey = pts[-1]
    tx, ty = -math.sin(a)*R, math.cos(a)*R*0.78; n = math.hypot(tx, ty); tx, ty = tx/n, ty/n
    L, Wd = 4.6*S, 3.4*S
    d.polygon([(ex + tx*L, ey + ty*L), (ex - ty*Wd, ey + tx*Wd), (ex + ty*Wd, ey - tx*Wd)], fill=col)
arc(-55, 48, OR)     # right side, clockwise (down)
arc(125, 228, CY)    # left side, clockwise (up)
small = big.reduce(S)
out.paste(small, (ix0, iy0))
# 4) back to palette indices, patch only the tile
cache = {}
def near(c):
    if c not in cache:
        cache[c] = min(range(256), key=lambda i: (pal[i][0]-c[0])**2 + (pal[i][1]-c[1])**2 + (pal[i][2]-c[2])**2)
    return cache[c]
o = out.load(); n = 0
for yy in range(ty0 - 3, ty0 + th + 3):
    for xx in range(tx0 - 3, tx0 + tw + 3):
        if o[xx, yy] != px[xx, yy]:
            raw[OFF + (H - 1 - yy)*W + xx] = near(o[xx, yy]); n += 1
print('changed px', n)
open('mainimg_new.bmp', 'wb').write(raw)
new = Image.open('mainimg_new.bmp').convert('RGB')
prev = Image.new('RGB', ((tw + 8)*3*5, (th + 8)*5))
for k, c in enumerate((1, 3, 4)):
    prev.paste(new.crop((X(c) - 4, Y(3) - 4, X(c) + tw + 4, Y(3) + th + 4)).resize(((tw + 8)*5, (th + 8)*5), Image.NEAREST), (k*(tw + 8)*5, 0))
prev.save('prev.png'); new.save('full.png')
