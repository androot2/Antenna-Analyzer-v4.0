# The tiles of the main menu: draws the 40 newer ones and writes all 60, packed, to bitmaps/tiles.h
#   python tiles.py [preview.png]      needs Pillow
# The 20 older tiles are copied from the present tiles.h (at first from mainimg.h). The empty tile
# (border, background, line) of the newer ones is their median.
# Which tile is where on the screen: table s_tiles in window/mainwnd.c, not here.
import math, os, re, sys
from PIL import Image, ImageDraw, ImageFont
BMP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'lcd', 'bitmaps')
W, H, TW, TH, G = 480, 272, 87, 58, 6
X = lambda c: 10 + c * (TW + G); Y = lambda r: G + r * (TH + G)
BG = (64, 64, 64)
CY, OR, WH = (65, 188, 254), (253, 140, 43), (232, 241, 252)
DIM, MID, FILL = (30, 62, 104), (42, 98, 168), (24, 58, 100)
YE, RE = (232, 200, 48), (250, 66, 40)
S = 8                                          # drawn 8 times larger, then reduced
FONT = 'C:/Windows/Fonts/DejaVuSansCondensed-Bold.ttf'

OLD = ['FREQ SWEEP', 'SINGLE FREQ', 'MULTI SWR', 'TUNE SWR', 'FIND SIGNAL', 'S21-GAIN', 'TDR MODE', 'QUARTZ DATA', 'L/C METER', 'WSPR',
       'SSTV', 'MORSE', 'DSP', 'RF GEN', 'SNAPSHOT', 'USB HS', 'TETRIS', '3D CUBE', 'FLIP SCREEN', 'CONFIG']
ident = lambda n: 'tile_' + re.sub('[^a-z0-9]+', '_', n.lower())
nums = lambda t: [int(v, 16) for v in re.findall(r'0x([0-9A-Fa-f]+)', t)]
# PackBits like: n < 128: n + 1 bytes follow; n >= 128: the next byte n - 125 times
def pack(d):
    o = bytearray(); i = 0
    while i < len(d):
        j = i
        while j < len(d) and d[j] == d[i] and j - i < 130: j += 1
        if j - i >= 3: o += bytes((j - i + 125, d[i])); i = j; continue
        k = i
        while k < len(d) and k - i < 128 and not (k + 2 < len(d) and d[k] == d[k + 1] == d[k + 2]): k += 1
        o.append(k - i - 1); o += d[i:k]; i = k
    return bytes(o)
def unpack(d):
    o = bytearray(); i = 0
    while i < len(d):
        n = d[i]
        if n < 128: o += d[i + 1:i + 2 + n]; i += n + 2
        else: o += d[i + 1:i + 2] * (n - 125); i += 2
    return bytes(o)
if os.path.exists(BMP + '/tiles.h'):
    h = open(BMP + '/tiles.h').read(); a = h.index('{', h.index('tile_pal')); pal_old = nums(h[a:h.index('};', a)])[:256]
    old = {n: unpack(bytes(nums(re.search(ident(n) + r'\[\] = \{(.*?)\};', h, re.S).group(1)))[1:]) for n in OLD}
else:
    r = bytes(nums(open(BMP + '/mainimg.h').read())); pal_old = [r[54 + 4 * i] | r[55 + 4 * i] << 8 | r[56 + 4 * i] << 16 for i in range(256)]
    old = {n: b''.join(r[1078 + (271 - Y(k // 5) - y) * W + X(k % 5):][:TW] for y in range(TH)) for k, n in enumerate(OLD)}
rgb = lambda v: (v >> 16, v >> 8 & 255, v & 255)
tiles = [{(x, y): rgb(pal_old[d[y * TW + x]]) for y in range(TH) for x in range(TW)} for d in old.values()]
frame = Image.new('RGB', (TW, TH)); f = frame.load()
for y in range(TH):
    for x in range(TW):
        f[x, y] = tuple(sorted(t[x, y][k] for t in tiles)[10] for k in range(3))
for y in range(4, TH - 3):                     # no traces of icons and texts: the row colour near the border
    if y not in (40, 41, 42):
        for x in range(5, TW - 5): f[x, y] = f[5, y]

class Pen:
    def __init__(s, im): s.d = ImageDraw.Draw(im)
    def line(s, p, c=CY, w=1.5, dash=0):
        p = [(x * S, y * S) for x, y in p]
        if dash:
            (x0, y0), (x1, y1) = p; n = max(1, int(math.hypot(x1 - x0, y1 - y0) / (dash * S)))
            for i in range(0, n, 2):
                a, b = i / n, min(1, (i + 1) / n)
                s.d.line([(x0 + (x1 - x0) * a, y0 + (y1 - y0) * a), (x0 + (x1 - x0) * b, y0 + (y1 - y0) * b)], fill=c, width=int(w * S))
            return
        s.d.line(p, fill=c, width=int(w * S), joint='curve')
        r = w * S / 2
        for x, y in (p[0], p[-1]): s.d.ellipse((x - r, y - r, x + r, y + r), fill=c)
    def curve(s, fn, x0, x1, c=CY, w=1.5): s.line([(x0 + (x1 - x0) * i / 160, fn(x0 + (x1 - x0) * i / 160)) for i in range(161)], c, w)
    def rect(s, x0, y0, x1, y1, c=CY, w=1.3, fill=None): s.d.rounded_rectangle((x0 * S, y0 * S, x1 * S, y1 * S), radius=int(1.4 * S), outline=c, width=int(w * S) if c else 0, fill=fill)
    def dot(s, x, y, r=2, c=OR): s.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), fill=c)
    def ring(s, x, y, r, c=CY, w=1.4): s.d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), outline=c, width=int(w * S))
    def arc(s, x, y, r, a0, a1, c=CY, w=1.5, ry=None): 
        ry = ry or r; s.line([(x + r * math.cos(math.radians(a0 + (a1 - a0) * i / 40)), y + ry * math.sin(math.radians(a0 + (a1 - a0) * i / 40))) for i in range(41)], c, w)
    def poly(s, p, c): s.d.polygon([(x * S, y * S) for x, y in p], fill=c)
    def arrow(s, x0, y0, x1, y1, c=OR, w=1.4, h=3.2, both=0):
        L = math.hypot(x1 - x0, y1 - y0); ux, uy = (x1 - x0) / L, (y1 - y0) / L
        s.line([(x0 + (ux * h if both else 0), y0 + (uy * h if both else 0)), (x1 - ux * h, y1 - uy * h)], c, w)
        for (x, y, k) in ((x1, y1, 1), (x0, y0, -1))[:1 + both]:
            s.poly([(x, y), (x - k * ux * h * 1.3 - uy * h * .75, y - k * uy * h * 1.3 + ux * h * .75), (x - k * ux * h * 1.3 + uy * h * .75, y - k * uy * h * 1.3 - ux * h * .75)], c)
    def text(s, x, y, t, c=WH, size=9): s.d.text((x * S, y * S), t, font=ImageFont.truetype(FONT, size * S), fill=c, anchor='mm')
    def coax(s, x0, x1, y, r=4):
        s.rect(x0, y - r, x1, y + r, CY, 1.3, FILL); s.d.ellipse(((x1 - 2) * S, (y - r) * S, (x1 + 2) * S, (y + r) * S), outline=CY, width=int(1.3 * S), fill=(8, 18, 34))
        s.line([(x1, y), (x1 + 6, y)], OR, 1.6)
    def grid(s, x0=9, y0=6, x1=78, y1=36):
        for x in range(x0 + 12, x1, 14): s.line([(x, y0), (x, y1)], DIM, .6, 1.5)
        for y in range(y0 + 9, y1, 10): s.line([(x0, y), (x1, y)], DIM, .6, 1.5)
        s.line([(x0, y1), (x1, y1)], MID, 1)
    def res(s, x, y0, y1, c=OR): # resistor, vertical
        s.line([(x, y0), (x, y0 + 4)], c, 1.2); s.rect(x - 3, y0 + 4, x + 3, y1 - 4, c, 1.3); s.line([(x, y1 - 4), (x, y1)], c, 1.2)
    def coil(s, x0, x1, y, n, c=CY, r=None):
        w = (x1 - x0) / n
        for i in range(n): s.arc(x0 + w * (i + .5), y, w / 2, 180, 360, c, 1.5, r or w * .7)

def ant_report(p):
    p.line([(17, 35), (17, 12)]); p.line([(17, 12), (9, 6)]); p.line([(17, 12), (25, 6)]); p.line([(17, 12), (17, 6)])
    p.rect(35, 5, 77, 36, CY, 1.3, FILL)
    for i, (l, c) in enumerate(((13, CY), (20, OR), (9, CY), (16, CY))):
        y = 10 + i * 7; p.dot(41, y, 1.5, c); p.line([(46, y), (46 + l, y)], c, 2); p.line([(70, y), (73, y)], WH, 1.4)
def dipole_trim(p):
    p.line([(8, 14), (41, 14)], CY, 2.2); p.line([(46, 14), (79, 14)], CY, 2.2); p.dot(41, 14, 1.8, WH); p.dot(46, 14, 1.8, WH)
    p.line([(42.5, 15), (42.5, 24)], MID, 1); p.line([(44.5, 15), (44.5, 24)], MID, 1)
    p.arrow(9, 30, 78, 30, OR, 1.4, both=1); p.line([(68, 7), (68, 21)], OR, 1.2, 1.6); p.line([(8, 26), (8, 34)], OR, 1.2); p.line([(79, 26), (79, 34)], OR, 1.2)
def feedpoint(p):
    p.line([(48, 8), (61, 8)], CY, 2); p.line([(66, 8), (79, 8)], CY, 2); p.dot(63.5, 9, 3.2, OR); p.ring(63.5, 9, 6, OR, 1)
    p.line([(63.5, 13), (63.5, 21), (57, 29), (30, 29)], MID, 3.4); p.line([(63.5, 13), (63.5, 21), (57, 29), (30, 29)], CY, 1.2)
    p.rect(9, 21, 30, 36, CY, 1.3, FILL); p.text(19.5, 28.7, 'Z', OR, 11); p.arrow(36, 21, 52, 11, WH, 1, 2.6)
def unun(p):
    p.ring(43, 20, 14, MID, 5); p.ring(43, 20, 16.5, CY, 1); p.ring(43, 20, 11.5, CY, 1)
    for a in range(125, 236, 22):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a)); p.line([(43 + 10 * c, 20 + 10 * s), (43 + 18 * c, 20 + 18 * s)], OR, 1.8)
    for a in range(-65, 66, 13):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a)); p.line([(43 + 10 * c, 20 + 10 * s), (43 + 18 * c, 20 + 18 * s)], CY, 1.4)
    p.line([(8, 10), (27, 10)], OR); p.line([(8, 30), (27, 30)], OR); p.line([(59, 8), (79, 8)]); p.line([(59, 32), (79, 32)])
def time_log(p):
    p.grid(); p.curve(lambda x: 23 - 5 * math.sin(x / 5) - 3 * math.sin(x / 2.3) - (x - 9) * .08, 9, 58)
    p.dot(58, 15.5, 2.2, OR); p.ring(69, 13, 8, OR, 1.4); p.line([(69, 13), (69, 8)], WH, 1.3); p.line([(69, 13), (73, 15)], WH, 1.3)
def cable_loss(p):
    p.coax(9, 32, 20, 5); x = lambda t: 42 + t * 36
    p.line([(42, 6), (42, 36), (79, 36)], MID, 1); p.curve(lambda v: 9 + ((v - 42) / 36) ** .6 * 22, 42, 78, OR, 1.8)
    p.text(68, 11, 'dB', WH, 8)
def cable_vf(p):
    p.coax(9, 71, 28, 5); p.arrow(12, 13, 38, 13, OR, 1.6); p.arrow(48, 13, 74, 13, CY, 1.6)
    for i in range(3): p.line([(12 + i * 5, 7.5), (19 + i * 5, 7.5)], (150, 90, 40), 1); 
    p.text(43, 13, 'v', WH, 9)
def cable_z0(p):
    p.ring(27, 20, 14, CY, 1.8); p.ring(27, 20, 11.5, MID, 1); p.dot(27, 20, 4, OR)
    p.line([(27, 20), (36.5, 10)], WH, 1, 1.4); p.text(60, 15, 'Z0', CY, 13); p.text(60, 29, '50 Ω', OR, 9)
def stub_cut(p):
    p.coax(8, 50, 24, 5); p.line([(57, 6), (57, 37)], OR, 1.2, 1.8)
    p.line([(64, 13), (78, 27)], WH, 1.6); p.line([(64, 27), (78, 13)], WH, 1.6); p.ring(66, 10.5, 3.4, OR, 1.5); p.ring(66, 29.5, 3.4, OR, 1.5)
    p.arrow(9, 12, 50, 12, CY, 1, 2.6, 1); p.text(29, 7.5, 'λ/4', WH, 7)
def stub_match(p):
    p.line([(8, 11), (70, 11)], CY, 1.8); p.line([(8, 17), (70, 17)], CY, 1.8)
    p.line([(38, 17), (38, 35)], OR, 1.8); p.line([(45, 11), (45, 35)], OR, 1.8); p.line([(38, 35), (45, 35)], OR, 1.8); p.dot(45, 11, 1.9, OR); p.dot(38, 17, 1.9, OR)
    p.rect(68, 7, 78, 21, WH, 1.4, FILL); p.arrow(48, 28, 66, 28, CY, 1, 2.6, 1)
def filt(p):
    p.grid(); g = lambda x: 36 - 28 / (1 + ((x - 43.5) / 15) ** 8)
    p.poly([(x, g(x)) for x in range(18, 70)], FILL); p.curve(g, 10, 77); p.line([(10, 14), (77, 14)], OR, 1, 1.6); p.dot(29, 14.2, 1.9); p.dot(58, 14.2, 1.9)
def amp(p):
    p.poly([(31, 5), (31, 35), (57, 20)], CY); p.poly([(33, 8.5), (33, 31.5), (53, 20)], FILL)
    p.curve(lambda x: 20 - 2.4 * math.sin((x - 8) / 2.55), 8, 24, OR, 1.4); p.line([(24, 20), (31, 20)], CY, 1.4)
    p.curve(lambda x: 20 - 11 * math.sin((x - 62) / 2.55), 62, 78, OR, 1.6); p.line([(57, 20), (62, 20)], CY, 1.4); p.text(40, 20, '+', WH, 11)
def coil(p):
    p.line([(8, 22), (14, 22)]); p.coil(14, 58, 22, 6, CY, 9); p.line([(58, 22), (64, 22)]); p.line([(15, 27), (57, 27)], OR, 1.6); p.line([(15, 30.5), (57, 30.5)], OR, 1.6)
    p.text(72, 20, 'Q', WH, 13)
def core(p):
    p.ring(27, 20, 14.5, OR, 6.5); p.ring(27, 20, 15, YE, .8)
    for a in range(-50, 51, 25):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a)); p.line([(27 + 6.5 * c, 20 + 6.5 * s), (27 + 16.5 * c, 20 + 16.5 * s)], CY, 2)
    p.line([(40, 9), (50, 6)], CY, 1.6); p.line([(40, 31), (50, 34)], CY, 1.6); p.text(66, 14, 'AL', WH, 11); p.text(66, 28, 'nH/n²', CY, 7)
def xtal(p):
    for i, (x, h, c) in enumerate(((14, 24, CY), (33, 19, CY), (52, 14, OR), (71, 9, CY))):
        p.line([(x - 7, 34 - h - 2), (x - 7, 34), ], c, 1.3) if 0 else None
        p.rect(x - 6, 30 - h, x + 6, 30, c, 1.4, FILL); p.line([(x - 2.5, 30), (x - 2.5, 36)], c, 1.2); p.line([(x + 2.5, 30), (x + 2.5, 36)], c, 1.2)
    p.arrow(36, 6, 76, 14, WH, 1, 2.6)
def sdr(p):
    p.line([(13, 34), (13, 13)]); p.line([(13, 13), (7, 6)]); p.line([(13, 13), (19, 6)]); p.line([(13, 13), (13, 6)])
    p.rect(26, 5, 79, 36, CY, 1.3, (10, 26, 52))
    q = lambda x: 18 - 9 * math.exp(-((x - 45) / 2.6) ** 2) - 5 * math.exp(-((x - 64) / 2) ** 2) - .8 * math.sin(x * 1.9)
    p.curve(q, 28.5, 76.5, CY, 1.2)
    for i in range(6):
        y = 21.5 + i * 2.4; p.line([(29, y), (76, y)], FILL, 1.4); p.line([(42.5 + (i % 2), y), (47.5 - (i % 2), y)], OR if i % 3 else YE, 1.5); p.line([(63, y), (65.5, y)], CY, 1.4)
def rf_level(p):
    for i in range(12):
        c = CY if i < 7 else (YE if i < 9 else RE); h = 7 + i * 1.7
        p.rect(9 + i * 5.8, 34 - h, 13 + i * 5.8, 34, None, 0, c if i < 9 else (70, 26, 26))
    p.text(24, 11, 'dBm', WH, 9)
def freq_meter(p):
    p.rect(8, 5, 79, 23, CY, 1.4, (10, 26, 52)); p.text(43.5, 14, '14.200.05', OR, 11)
    sq = []; 
    for i in range(5): sq += [(9 + i * 14, 35), (9 + i * 14, 28), (16 + i * 14, 28), (16 + i * 14, 35)]
    p.line(sq + [(79, 35)], CY, 1.4)
def harmonics(p):
    p.line([(8, 36), (79, 36)], MID, 1)
    for i, (x, h) in enumerate(((16, 29), (31, 15), (46, 20), (61, 9), (75, 5))):
        c = CY if i else OR; p.line([(x, 35), (x, 36 - h)], c, 3.2); p.text(x + (6 if i < 4 else 0), 36 - h - (1 if i < 4 else 6), str(i + 1), WH, 7)
def sweep_gen(p):
    ph = [0.0]
    pts = []
    for i in range(400):
        t = i / 399; ph[0] += (.035 + .16 * t * t) ; pts.append((8 + 70 * t, 15 - 9 * math.sin(ph[0])))
    p.line(pts, CY, 1.4); p.arrow(10, 32, 77, 32, OR, 1.6); p.line([(10, 29), (10, 35)], OR, 1.4)

TILES = [('ANT REPORT', ant_report), ('DIPOLE TRIM', dipole_trim), ('FEEDPOINT Z', feedpoint), ('UNUN/BALUN', unun), ('TIME LOG', time_log),
         ('CABLE LOSS', cable_loss), ('CABLE Vf', cable_vf), ('CABLE Z0', cable_z0), ('STUB CUT', stub_cut), ('STUB MATCH', stub_match),
         ('FILTER', filt), ('AMP GAIN', amp), ('COIL/CHOKE', coil), ('CORE', core), ('XTAL SORT', xtal),
         ('SDR RX', sdr), ('RF LEVEL', rf_level), ('FREQ METER', freq_meter), ('HARMONICS', harmonics), ('SWEEP GEN', sweep_gen)]

def speaker(p, x, y, c=CY):
    p.poly([(x, y - 4), (x + 5, y - 4), (x + 11, y - 10), (x + 11, y + 10), (x + 5, y + 4), (x, y + 4)], c)
def mic(p, x, y):
    p.rect(x - 4, y - 11, x + 4, y + 3, CY, 1.4, FILL); p.arc(x, y - 1, 8, 0, 180, CY, 1.3); p.line([(x, y + 7), (x, y + 12)]); p.line([(x - 5, y + 12), (x + 5, y + 12)])
def mast(p, x, c=CY):
    p.line([(x, 35), (x, 13)], c); p.line([(x, 13), (x - 7, 6)], c); p.line([(x, 13), (x + 7, 6)], c); p.line([(x, 13), (x, 6)], c)
def waves(p, x, y, c=OR, n=3, d=1):
    for i in range(n): p.arc(x, y, 6 + i * 5, -40 if d > 0 else 140, 40 if d > 0 else 220, c, 1.4)
def audio_gen(p):
    speaker(p, 11, 21); waves(p, 21, 21, CY, 2); p.curve(lambda x: 20 - 11 * math.sin((x - 42) / 5.8), 42, 78, OR, 1.8)
def sstv_tx(p):
    p.rect(8, 7, 47, 35, CY, 1.3, FILL)
    for i, c in enumerate(((235, 235, 235), YE, CY, (70, 200, 90), (200, 80, 200), RE)): p.d.rectangle(((10.5 + i * 5.7) * S, 9.5 * S, (16.2 + i * 5.7) * S, 32.5 * S), fill=c)
    p.arrow(51, 21, 62, 21, OR, 1.6); waves(p, 58, 21, CY, 3)
def cw_beacon(p):
    mast(p, 18); waves(p, 20, 10, OR, 2); waves(p, 16, 10, OR, 2, -1); x = 40
    for w in (9, 3, 9, 3): p.line([(x, 17), (x + w, 17)], CY, 3); x += w + 4.5
    x = 40
    for w in (9, 9, 3, 9): p.line([(x, 28), (x + w, 28)], OR, 3); x += w + 4.5
def bits(p, y, seq, c=CY, x0=9, w=7, h=9):
    q = []
    for i, b in enumerate(seq): q += [(x0 + i * w, y - h * b), (x0 + (i + 1) * w, y - h * b)]
    p.line(q, c, 1.5)
def rtty_tx(p):
    bits(p, 18, (1, 0, 1, 0, 1, 1, 0, 1, 0, 1)); p.text(26, 29, 'RYRY', WH, 10); p.arrow(48, 29, 77, 29, OR, 1.6)
def rtty_rx(p):
    p.line([(10, 36), (46, 36)], MID, 1)
    for x in (20, 34): p.curve(lambda v, x=x: 35 - 25 * math.exp(-((v - x) / 2.2) ** 2), x - 7, x + 7, OR if x == 20 else CY, 1.6)
    p.arrow(46, 20, 57, 20, WH, 1.2, 2.6); p.text(69, 14, 'RY', CY, 11); p.text(69, 27, 'RY', OR, 11)
def cw_trainer(p):
    p.arc(24, 20, 13, 180, 360, CY, 2); p.rect(8, 19, 14, 32, CY, 1.3, FILL); p.rect(34, 19, 40, 32, CY, 1.3, FILL)
    p.line([(49, 14), (52, 14)], OR, 3); p.line([(58, 14), (67, 14)], OR, 3); p.text(58, 28, 'A ?', WH, 12)
def psk31(p):
    q = lambda x: 16 - 9 * math.sin((x - 8) / 2.2 + (math.pi if x > 34 else 0) + (math.pi if x > 58 else 0)) * abs(math.cos(math.pi * (x - 46) / 24) if 34 < x < 58 else math.sin(math.pi * (min(x, 34) - 10) / 48) if x <= 34 else math.sin(math.pi * (82 - x) / 48))
    p.curve(q, 9, 78, CY, 1.4); p.line([(34, 6), (34, 27)], OR, 1, 1.6); p.line([(58, 6), (58, 27)], OR, 1, 1.6)
    p.text(22, 33, '1', WH, 8); p.text(46, 33, '0', WH, 8); p.text(69, 33, '0', WH, 8)
def aprs(p):
    p.rect(8, 6, 50, 36, MID, 1.2, (10, 26, 52)); p.line([(8, 27), (22, 20), (34, 23), (50, 12)], MID, 1.6); p.line([(24, 6), (30, 36)], MID, 1.2)
    p.dot(32, 15, 6, OR); p.poly([(27, 18), (37, 18), (32, 28)], OR); p.dot(32, 15, 2.4, WH); p.line([(58, 35), (58, 17)], CY, 1.6); p.rect(55, 23, 64, 36, CY, 1.3, FILL); waves(p, 60, 13, CY, 2)
def dtmf(p):
    for r in range(3):
        for c in range(4):
            a = (r, c) == (1, 2); p.rect(10 + c * 10, 5 + r * 11, 18 + c * 10, 14 + r * 11, OR if a else CY, 1.1, (90, 56, 0) if a else FILL); p.text(14 + c * 10, 9.6 + r * 11, '123A456B789C'[r * 4 + c], WH, 6)
    p.curve(lambda x: 20 - 7 * (math.sin((x - 55) / 1.5) + .8 * math.sin((x - 55) / .95)) / 1.5, 54, 79, OR, 1.1)
def scope(p):
    p.rect(8, 5, 79, 36, CY, 1.4, (10, 26, 52))
    for x in range(20, 79, 12): p.line([(x, 7), (x, 34)], DIM, .6)
    p.line([(10, 20.5), (77, 20.5)], DIM, .8); p.curve(lambda x: 20.5 - 10 * math.sin((x - 10) / 6.2) - 3 * math.sin((x - 10) / 2.07), 10, 77, OR, 1.7)
def ncdxf(p):
    p.ring(25, 20.5, 15, CY, 1.4); p.arc(25, 20.5, 6.5, 0, 360, MID, 1, 15); p.line([(10, 20.5), (40, 20.5)], MID, 1); p.line([(12.5, 13), (37.5, 13)], MID, .8); p.line([(12.5, 28), (37.5, 28)], MID, .8)
    for x, y, c in ((18, 12, OR), (33, 17, YE), (22, 28, OR), (31, 29, WH)): p.dot(x, y, 2, c)
    p.ring(63, 20.5, 13, CY, 1.4); p.line([(63, 20.5), (63, 11)], WH, 1.5); p.line([(63, 20.5), (69, 24)], OR, 1.5)
def band_noise(p):
    import random; r = random.Random(4); p.line([(8, 36), (79, 36)], MID, 1)
    p.line([(9 + i * 1.4, 27 + r.uniform(-5, 5)) for i in range(50)], CY, 1.1); p.line([(9, 17), (79, 17)], OR, 1.1, 1.8); p.text(66, 10, 'S 3', WH, 9)
def pattern(p):
    for k in (15, 9): p.ring(34, 20.5, k, MID, .9)
    q = []
    for i in range(121):
        a = 2 * math.pi * i / 120; g = 15 * max(abs(math.cos(a / 2)) ** 5, .32 * abs(math.sin(1.5 * a))); q.append((34 + g * math.cos(a), 20.5 - g * math.sin(a)))
    p.line(q, OR, 1.7); p.arrow(56, 20.5, 76, 20.5, CY, 1.5)
def ab_test(p):
    mast(p, 17); mast(p, 70, OR); p.text(30, 28, 'A', CY, 11); p.text(56, 28, 'B', OR, 11); p.arrow(30, 13, 57, 13, WH, 1.2, 2.8, 1)
def band_info(p):
    for i, (l, c) in enumerate(((20, CY), (30, OR), (14, CY))): y = 10 + i * 10.5; p.dot(12, y, 2, c); p.line([(18, y), (18 + l, y)], c, 2.2)
    p.text(65, 14, 'FT8', WH, 9); p.text(65, 27, 'SWR', OR, 8)
def calculator(p):
    p.rect(26, 4, 61, 37, CY, 1.5, FILL); p.rect(29.5, 7.5, 57.5, 15, OR, 1, (10, 26, 52)); p.text(49, 11.4, '73.5', OR, 6.5)
    for r in range(3):
        for c in range(4): p.d.rectangle(((30 + c * 7.2) * S, (18.5 + r * 6) * S, (34.5 + c * 7.2) * S, (22 + r * 6) * S), fill=OR if c == 3 else CY)
def trap(p):
    p.line([(8, 20), (20, 20)]); p.line([(67, 20), (79, 20)]); p.line([(20, 11), (20, 30)]); p.line([(67, 11), (67, 30)]); p.coil(20, 67, 13, 5, CY, 7)
    p.line([(20, 30), (40.5, 30)], OR); p.line([(46.5, 30), (67, 30)], OR); p.line([(40.5, 24), (40.5, 36)], OR, 1.8); p.line([(46.5, 24), (46.5, 36)], OR, 1.8)
def ferrite(p):
    p.ring(24, 20.5, 15, MID, 7); p.ring(24, 20.5, 15.5, CY, 1); p.ring(24, 20.5, 8, CY, 1); p.text(63, 11, "µ'  µ''", WH, 8)
    p.curve(lambda x: 21 + 13 / (1 + math.exp((60 - x) / 3)), 46, 78, CY, 1.5); p.curve(lambda x: 34 - 9 * math.exp(-((x - 64) / 6) ** 2), 46, 78, OR, 1.5)
def attenuator(p):
    p.line([(8, 11), (27, 11)]); p.rect(27, 7, 60, 15, OR, 1.5, FILL); p.line([(60, 11), (79, 11)]); p.res(18, 11, 34, CY); p.res(69, 11, 34, CY); p.line([(8, 34), (79, 34)], CY); p.text(43.5, 25, '-10 dB', WH, 8.5)
def self_test(p):
    p.rect(11, 5, 49, 36, CY, 1.4, FILL)
    for i in range(3): y = 11.5 + i * 9.2; p.line([(16, y), (18.5, y + 2.6), (23, y - 3)], (80, 200, 110), 1.6); p.line([(28, y), (43, y)], CY, 1.6)
    p.ring(66, 18, 8.5, OR, 1.8); p.line([(72, 24.5), (78, 32)], OR, 2.6)

TILES3 = [('AUDIO GEN', audio_gen), ('SSTV TX', sstv_tx), ('CW BEACON', cw_beacon), ('RTTY TX', rtty_tx), ('CW TRAINER', cw_trainer),
          ('RTTY RX', rtty_rx), ('PSK31 RX', psk31), ('APRS RX', aprs), ('DTMF', dtmf), ('SCOPE', scope),
          ('NCDXF', ncdxf), ('BAND NOISE', band_noise), ('ANT PATTERN', pattern), ('A/B TEST', ab_test), ('BAND INFO', band_info),
          ('CALCULATOR', calculator), ('TRAP', trap), ('FERRITE', ferrite), ('ATTENUATOR', attenuator), ('SELF TEST', self_test)]

corner = Image.new('L', (TW, TH), 255); cm = corner.load()   # the pixels outside the rounded border stay grey (as in the frame)
font = ImageFont.truetype(FONT, 10)
def group(tiles):                              # 20 tiles with one palette: {name: indices}, palette, picture
    page = Image.new('RGB', (W, H), BG)
    for i, (name, draw) in enumerate(tiles):
        big = frame.resize((TW * S, TH * S), Image.NEAREST); draw(Pen(big))
        t = frame.copy(); t.paste(big.crop((5 * S, 3 * S, (TW - 5) * S, 39 * S)).reduce(S), (5, 3))
        d = ImageDraw.Draw(t); w = d.textlength(name, font=font); d.text(((TW - w) / 2, 46), name, font=font, fill=WH, anchor='lt')
        page.paste(t, (X(i % 5), Y(i // 5)))
    q = page.quantize(255, Image.MEDIANCUT, dither=Image.NONE); pal = q.getpalette()[:765] + [0] * 3
    out = q.load(); src = page.load(); pal[765:768] = BG       # exact background: the status bar texts are drawn on it
    for y in range(H):
        for x in range(W):
            if src[x, y] == BG: out[x, y] = 255
    return {n: bytes(out[X(i % 5) + x, Y(i // 5) + y] for y in range(TH) for x in range(TW)) for i, (n, _) in enumerate(tiles)}, [pal[3 * i] << 16 | pal[3 * i + 1] << 8 | pal[3 * i + 2] for i in range(256)], page
new, pal_new, _ = group(TILES)
new3, pal3, page = group(TILES3)
total = 0
with open(BMP + '/tiles.h', 'w', newline='\n') as o:
    o.write('// Tiles of the main menu, %d x %d, generated by tools/icon/tiles.py\n// First byte: palette. Then packed palette indices, see LCD_DrawPacked().\n' % (TW, TH))
    o.write('const uint32_t tile_pal[3][256] = {\n')
    for v in (pal_old, pal_new, pal3): o.write('    {' + ',\n     '.join(', '.join('0x%06X' % c for c in v[i:i + 12]) for i in range(0, 256, 12)) + '},\n')
    o.write('};\n')
    for k, group in enumerate((old, new, new3)):
        for n, d in group.items():
            b = bytes([k]) + pack(d); assert unpack(b[1:]) == d; total += len(b)
            o.write('const unsigned char %s[] = {\n' % ident(n) + ''.join('    ' + ', '.join('0x%02X' % v for v in b[i:i + 24]) + ',\n' for i in range(0, len(b), 24)) + '};\n')
print('tiles', total, 'B + palettes 3072 B')
if len(sys.argv) > 1: page.resize((W * 3, H * 3), Image.NEAREST).save(sys.argv[1])
