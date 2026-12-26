import math
from PIL import Image, ImageDraw, ImageFont
raw = bytearray(open('mainimg.bmp', 'rb').read())
im = Image.open('mainimg.bmp'); rgb = im.convert('RGB'); px = rgb.load()
pal = [(raw[54 + 4*i + 2], raw[54 + 4*i + 1], raw[54 + 4*i]) for i in range(256)]
OFF, W, H = 0x436, 480, 272
tw, th, g = 87, 58, 6
X = lambda c: 10 + c*(tw + g); Y = lambda r: g + r*(th + g)
cx0, cy0 = X(4), Y(3); tx0, ty0 = X(2), Y(3)
out = rgb.copy(); o = out.load()
for yy in range(38, th):
    for xx in range(tw): o[tx0 + xx, ty0 + yy] = px[cx0 + xx, cy0 + yy]
for yy in range(44, 56):
    for xx in range(8, tw - 8): o[tx0 + xx, ty0 + yy] = px[cx0 + 8, cy0 + yy]
f = ImageFont.truetype('C:/Windows/Fonts/DejaVuSansCondensed-Bold.ttf', 10)
m = Image.new('L', (tw, th), 0); d = ImageDraw.Draw(m); txt = '3D CUBE'; w = d.textlength(txt, font=f)
d.text(((tw - w)/2, 46), txt, font=f, fill=255, anchor='lt'); mp = m.load(); WH = (232, 241, 252)
for yy in range(40, th - 2):
    for xx in range(4, tw - 4):
        a = mp[xx, yy] / 255
        if a:
            b = o[tx0 + xx, ty0 + yy]; o[tx0 + xx, ty0 + yy] = tuple(int(b[k]*(1-a) + WH[k]*a + .5) for k in range(3))
# icon: isometric cube, coral / cream / dark faces, starburst on the front faces
S = 4; ix0, iy0, iw, ih = tx0 + 4, ty0 + 3, tw - 8, 36
big = out.crop((ix0, iy0, ix0 + iw, iy0 + ih)).resize((iw*S, ih*S), Image.NEAREST); d = ImageDraw.Draw(big)
cx, cy, r = iw/2*S, (ih/2 + 0.5)*S, 16.5*S
c30, s30 = math.cos(math.radians(30)), 0.5
top = (cx, cy - r); ul = (cx - r*c30, cy - r*s30); ur = (cx + r*c30, cy - r*s30)
mid = (cx, cy); ll = (cx - r*c30, cy + r*s30); lr = (cx + r*c30, cy + r*s30); bot = (cx, cy + r)
CORAL, CREAM, CLAY = (217, 119, 87), (244, 240, 232), (150, 78, 56)
d.polygon([top, ur, mid, ul], fill=CREAM); d.polygon([ul, mid, bot, ll], fill=CORAL); d.polygon([mid, ur, lr, bot], fill=CLAY)
def burst(c, ex, ey, col, rad):   # ex, ey: face axes (vectors), rays mapped onto the face
    for k in range(10):
        a = math.radians(k*36 + 9); L = rad*(1.0 if k % 2 == 0 else 0.72)
        p = (c[0] + (math.cos(a)*ex[0] + math.sin(a)*ey[0])*L, c[1] + (math.cos(a)*ex[1] + math.sin(a)*ey[1])*L)
        d.line([c, p], fill=col, width=int(1.5*S))
        d.ellipse((p[0] - .75*S, p[1] - .75*S, p[0] + .75*S, p[1] + .75*S), fill=col)
fc = ((ul[0] + bot[0])/2, (ul[1] + bot[1])/2)
burst(fc, (c30, s30), (0, 1), CREAM, 6.5*S)           # left face
tc = ((top[0] + mid[0])/2, (top[1] + mid[1])/2)
burst(tc, (c30, s30), (-c30, s30), CORAL, 5.5*S)      # top face
rc = ((mid[0] + lr[0])/2, (mid[1] + lr[1])/2)
burst(rc, (c30, -s30), (0, 1), (225, 140, 110), 6.5*S) # right face
for a, b in ((top, ur), (ur, lr), (lr, bot), (bot, ll), (ll, ul), (ul, top), (ul, mid), (mid, ur), (mid, bot)):
    d.line([a, b], fill=(255, 236, 220), width=int(0.8*S))
out.paste(big.reduce(S), (ix0, iy0))
from collections import Counter
cnt = Counter(raw[OFF:OFF + W*H])
free = [k for k, _ in sorted(cnt.items(), key=lambda x: x[1])[:24]]
keep = [k for k in range(256) if k not in free]
d2 = lambda a, b: sum((a[k] - b[k])**2 for k in range(3))
remap = {f: min(keep, key=lambda k: d2(pal[k], pal[f])) for f in free}
for p in range(OFF, OFF + W*H):
    if raw[p] in remap: raw[p] = remap[raw[p]]
o = out.load()
chg = [(xx, yy) for yy in range(ty0 - 3, ty0 + th + 3) for xx in range(tx0 - 3, tx0 + tw + 3) if o[xx, yy] != px[xx, yy]]
# colours of the new pixels that the old palette does not have
far = [o[x, y] for x, y in chg if min(d2(pal[k], o[x, y]) for k in keep) > 120]
if far:
    q = Image.new('RGB', (len(far), 1)); q.putdata(far)
    qp = q.quantize(colors=len(free), method=Image.Quantize.MEDIANCUT).getpalette()[:3*len(free)]
    newc = [tuple(qp[3*k:3*k + 3]) for k in range(len(qp)//3)]
else:
    newc = []
for slot, c in zip(free, newc):
    pal[slot] = c; raw[54 + 4*slot:54 + 4*slot + 3] = bytes((c[2], c[1], c[0]))
use = keep + free[:len(newc)]
cache = {}
def near(c):
    if c not in cache: cache[c] = min(use, key=lambda i: d2(pal[i], c))
    return cache[c]
for xx, yy in chg: raw[OFF + (H - 1 - yy)*W + xx] = near(o[xx, yy])
print('freed', len(free), 'new colours', len(newc), 'far px', len(far))
open('mainimg_new2.bmp', 'wb').write(raw)
new = Image.open('mainimg_new2.bmp').convert('RGB')
prev = Image.new('RGB', ((tw + 8)*3*5, (th + 8)*5))
for k, c in enumerate((2, 3, 4)):
    prev.paste(new.crop((X(c) - 4, Y(3) - 4, X(c) + tw + 4, Y(3) + th + 4)).resize(((tw + 8)*5, (th + 8)*5), Image.NEAREST), (k*(tw + 8)*5, 0))
prev.save('prev2.png')
