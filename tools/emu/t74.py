# SSTV: a test picture sent in each mode with noise, compared pixel by pixel with the received one.
#   python t74.py MODE [novis] [slow] [full]     MODE: r36 r72 m1 m2 s1 s2 sdx pd50 ... pd290 sc2 p3 p5 p7; bad = unknown VIS code
#   novis: starts from the syncs alone; slow: sender's clock 0.2 % off; full: the whole picture, else the first and the last lines
# The timing here is written out as in the "Dayton Paper", on purpose not taken from the table in sstv.c.
from emu import *
import array, random
mode = sys.argv[1] if len(sys.argv) > 1 else 'r36'; opt = sys.argv[2:]
random.seed(1); FS = 15997.02; SY, BK = 1200, 1500
def mart(t): return lambda p, y: [(SY, 4.862), (BK, .572), (p('G', y), t), (BK, .572), (p('B', y), t), (BK, .572), (p('R', y), t), (BK, .572)]
def scot(t): return lambda p, y: [(BK, 1.5), (p('G', y), t), (BK, 1.5), (p('B', y), t), (SY, 9), (BK, 1.5), (p('R', y), t)]
def pd(t): return lambda p, y: [(SY, 20), (BK, 2.08), (p('Y', y), t), (p('V', y), t), (p('U', y), t), (p('Y', y + 1), t)]
def pas(s, q, t): return lambda p, y: [(SY, s), (BK, q), (p('R', y), t), (BK, q), (p('G', y), t), (BK, q), (p('B', y), t), (BK, q)]
r36 = lambda p, y: [(SY, 9), (BK, 3), (p('Y', y), 88), (2300 if y & 1 else 1500, 4.5), (1900, 1.5), (p('U' if y & 1 else 'V', y), 44)]
r72 = lambda p, y: [(SY, 9), (BK, 3), (p('Y', y), 138), (BK, 4.5), (1900, 1.5), (p('V', y), 69), (2300, 4.5), (BK, 1.5), (p('U', y), 69)]
sc2 = lambda p, y: [(SY, 5.5225), (BK, .5), (p('R', y), 235), (p('G', y), 235), (p('B', y), 235)]
M = {'r36': ('Robot36', 8, 320, 240, r36), 'r72': ('Robot72', 12, 320, 240, r72), 'm1': ('Martin M1', 44, 320, 256, mart(146.432)), 'm2': ('Martin M2', 40, 320, 256, mart(73.216)),
     's1': ('Scottie S1', 60, 320, 256, scot(138.24)), 's2': ('Scottie S2', 56, 320, 256, scot(88.064)), 'sdx': ('Scottie DX', 76, 320, 256, scot(345.6)),
     'pd50': ('PD50', 93, 320, 256, pd(91.52)), 'pd90': ('PD90', 99, 320, 256, pd(170.24)), 'pd120': ('PD120', 95, 640, 496, pd(121.6)), 'pd160': ('PD160', 98, 512, 400, pd(195.584)),
     'pd180': ('PD180', 96, 640, 496, pd(183.04)), 'pd240': ('PD240', 97, 640, 496, pd(244.48)), 'pd290': ('PD290', 94, 800, 616, pd(228.8)), 'sc2': ('SC2-180', 55, 320, 256, sc2),
     'p3': ('Pasokon P3', 113, 640, 496, pas(5.208, 1.042, 133.333)), 'p5': ('Pasokon P5', 114, 640, 496, pas(7.813, 1.563, 200)), 'p7': ('Pasokon P7', 115, 640, 496, pas(10.417, 2.083, 266.666))}
name, vis, w, h, line = M['r36' if mode == 'bad' else mode]
if mode == 'bad': vis = 3
per = 2 if mode.startswith('pd') else 1
def rgb(x, y):                               # x 0..1: smooth colours with a white bar; its place shows a shift
    v = y / h
    return (235, 235, 235) if .45 < x < .55 else (40 + 180 * x, 210 - 150 * x, 60 + 140 * v)
MAT = {'Y': (16, .257, .504, .098), 'U': (128, -.148, -.291, .439), 'V': (128, .439, -.368, -.071)}
def scan(c, y):
    def f(x):
        p = rgb(x, y); v = p['RGB'.index(c)] if c in 'RGB' else MAT[c][0] + sum(a * b for a, b in zip(MAT[c][1:], p))
        return 1500 + v * 800 / 255
    return f
full = 'full' in opt; HEAD, TAIL = (h, 0) if full else (12, 6)
rows = list(range(0, HEAD, per)) + list(range(h - TAIL, h, per))
seg = [(BK, 80)]; skip = 0
if 'novis' not in opt:
    bits = [vis >> i & 1 for i in range(7)]; bits.append(sum(bits) & 1)
    seg += [(1900, 300), (SY, 10), (1900, 300), (SY, 30)] + [(1100 if b else 1300, 30) for b in bits] + [(SY, 30)] + ([(SY, 9)] if mode[0] == 's' and mode != 'sc2' else [])
sound, ph, err = array.array('h'), 0.0, 0.0; jump = None; K = FS / 1000 * (1.002 if 'slow' in opt else 1)
def emit(f, ms):
    global ph, err
    n = ms * K + err; m = int(n); err = n - m
    for i in range(m):
        ph += 2 * math.pi * (f(i / m) if callable(f) else f) / FS
        sound.append(int(6000 * math.sin(ph) + random.gauss(0, 60)))
for f, ms in seg: emit(f, ms)
for y in rows:
    if TAIL and y == h - TAIL: jump = len(sound)          # the rows between are skipped: s_line set by hand
    for f, ms in line(scan, y): emit(f, ms)
    if y == 0: L0 = len(sound)
    if y == per: LINE = len(sound) - L0
emit(BK, 200)
if 'novis' in opt and jump: jump = None; TAIL = 0
e = Emu(); e.init(0); cur = None
for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():
    t = y['st_info']['type']
    if t == 'STT_FILE': cur = y.name; continue
    if cur and cur.endswith('sstv.c') and y['st_info']['bind'] == 'STB_LOCAL' and t in ('STT_FUNC', 'STT_OBJECT'): e.sym[y.name] = y['st_value']; e.size[y.name] = y['st_size']
N = 49152; pos = [0]; seen = {}; saved = []; msgs = set()
def grab(q):
    seen['img'] = bytes(q.u.mem_read(q.var('s_img'), w * h * 3)); seen['line'] = q.var('s_line'); seen['msg'] = q.cstr(q.sym['s_msg'])
def dma(q):
    msgs.add(q.cstr(q.sym['s_msg']))
    if jump and pos[0] >= jump + int(40 * K) and 'j' not in seen: seen['j'] = q.var('s_line'); q.var('s_line', h - TAIL)
    n = min(256, len(sound) - pos[0])
    if n <= 0 and 'end' not in seen:
        seen['end'] = 1; q.cur = None
        q.script = [('do', grab), ('idle', 8), ('shot', mode), ('tap', 400, 210), ('idle', 8), ('shot', 'saved'), ('tap', 400, 165), ('idle', 8), ('shot', 'cleared'), ('tap', 400, 250), ('idle', 9)]
    if n <= 0: return pos[0] * 2 % N
    b = array.array('h', [v for v in sound[pos[0]:pos[0] + n] for _ in (0, 1)]).tobytes(); p = pos[0] * 2 % N; k = (N - p) * 2
    q.u.mem_write(q.sym['s_dma'] + p * 2, b[:k])
    if len(b) > k: q.u.mem_write(q.sym['s_dma'], b[k:])
    pos[0] += n; q.tick += 16; return pos[0] * 2 % N
e.stub('dma_write_pos', dma); e.stub('SND_MicStart', 1); e.stub('DSP_Init', 0)
e.stub('HAL_GetTick', lambda q: q.tick)
for n in ('f_open', 'f_mkdir', 'f_close'): e.stub(n, 0)
def fw(q): saved.append(bytes(q.u.mem_read(q.r(1), q.r(2)))); q.w32(q.r(3), q.r(2)); return 0
e.stub('f_write', fw)
e.call('SSTV_Proc', (), [('idle', 10 ** 9)], tmo=110)
img = seen['img']
if mode == 'bad': ok = 'VIS 3: unknown mode' in msgs and 'Receiving (VIS)' not in msgs; print(msgs)   # Robot36 lines follow: found by the syncs
else:
    off = seen['line'] - h if full or TAIL else 0; first = 2 if 'novis' in opt else 0      # without VIS the third line becomes the first
    done = [y for y in rows if TAIL or full or y + first * per < HEAD]; bad = []; tot = n = 0
    for y0 in done[1:]:                                # the first line has no sync of its own
        for y in range(y0, y0 + per):
            src = y + first * per
            for x in range(4, w - 6, 3):
                fx = (x + .5) / w
                if min(abs(fx - .45), abs(fx - .55)) * w < (12 if mode in ('r36', 'r72') or w > 320 else 6): continue
                a = rgb(fx, src); b = img[(y * w + x) * 3:(y * w + x) * 3 + 3]; d = max(abs(a[0] - b[2]), abs(a[1] - b[1]), abs(a[2] - b[0])); tot += d; n += 1; bad.append(d)
    bad.sort(); mean = tot / n; p99 = bad[len(bad) * 99 // 100]
    good = seen['line'] == h and seen['msg'] == 'Picture complete' if TAIL or full else 0 <= seen['line'] - (len(rows) - 2) * per <= 1   # the pause at the end may count as a line
    bmp = b''.join(saved); want = b''.join(img[y * w * 3:(y + 1) * w * 3] for y in range(h - 1, -1, -1))
    save = len(bmp) == 54 + w * h * 3 and bmp[54:] == want and struct.unpack('<2I', bmp[18:26]) == (w, h)
    title = e.var('s_m'); title = e.cstr(e.r32(title))
    ok = title == name and good and mean < 6 and p99 < 25 and save
    print(title, 'rows', seen['line'], 'of', h, seen['msg'], '| error mean %.1f, 99%% below %d' % (mean, p99), '| line %.1f ms' % (LINE / K), '| BMP', save)
e.sheet(T + '/o/t74_%s.png' % '_'.join(sys.argv[1:] or ['r36']), 3)
print('RESULT', 'OK' if ok else 'FAIL')
