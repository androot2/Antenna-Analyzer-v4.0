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
CY, OR, F1, F2, F3 = (65, 188, 254), (253, 140, 43), (37, 76, 122), (19, 44, 78), (12, 28, 52)
d.polygon([top, ur, mid, ul], fill=F1); d.polygon([ul, mid, bot, ll], fill=F2); d.polygon([mid, ur, lr, bot], fill=F3)
# starburst on the front-left face, mapped onto the face plane
fc = ((ul[0] + bot[0])/2, (ul[1] + bot[1])/2); ex, ey = (c30, s30), (0, 1)
for k in range(4):
    t = math.radians(k*45 + 22.5); L = 5.6*S
    p1 = (fc[0] + math.cos(t)*L, fc[1] + math.sin(t)*L); p2 = (fc[0] - math.cos(t)*L, fc[1] - math.sin(t)*L)
    d.line([p1, p2], fill=OR, width=int(1.6*S))
    for p in (p1, p2): d.ellipse((p[0] - .8*S, p[1] - .8*S, p[0] + .8*S, p[1] + .8*S), fill=OR)
for a2, b2 in ((top, ur), (ur, lr), (lr, bot), (bot, ll), (ll, ul), (ul, top), (ul, mid), (mid, ur), (mid, bot)):
    d.line([a2, b2], fill=CY, width=int(1.5*S))
for p in (top, ur, lr, bot, ll, ul, mid):
    d.ellipse((p[0] - .75*S, p[1] - .75*S, p[0] + .75*S, p[1] + .75*S), fill=CY)
# rotation hint: small orange arc arrow at the right
import math as m
R2 = 25*S; pts = [(cx + R2*m.cos(m.radians(t)), cy + R2*0.45*m.sin(m.radians(t))) for t in range(-35, 36, 3)]
d.line(pts, fill=OR, width=int(1.4*S))
ex2, ey2 = pts[-1]; d.polygon([(ex2 - 3.8*S, ey2 + 0.6*S), (ex2 + 1.6*S, ey2 - 3.2*S), (ex2 + 1.2*S, ey2 + 2.8*S)], fill=OR)
out.paste(big.reduce(S), (ix0, iy0))
cache = {}
def near(c):
    if c not in cache: cache[c] = min(range(256), key=lambda i: sum((pal[i][k] - c[k])**2 for k in range(3)))
    return cache[c]
o = out.load()
for yy in range(ty0 - 3, ty0 + th + 3):
    for xx in range(tx0 - 3, tx0 + tw + 3):
        if o[xx, yy] != px[xx, yy]: raw[OFF + (H - 1 - yy)*W + xx] = near(o[xx, yy])
open('mainimg_new2.bmp', 'wb').write(raw)
new = Image.open('mainimg_new2.bmp').convert('RGB')
prev = Image.new('RGB', ((tw + 8)*3*5, (th + 8)*5))
for k, c in enumerate((2, 3, 4)):
    prev.paste(new.crop((X(c) - 4, Y(3) - 4, X(c) + tw + 4, Y(3) + th + 4)).resize(((tw + 8)*5, (th + 8)*5), Image.NEAREST), (k*(tw + 8)*5, 0))
prev.save('prev2.png')
