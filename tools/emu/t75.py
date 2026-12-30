# Functions of the left menu page (page3.c, calc.c, SSTV TX) with known signals.
#   python t75.py rtty|psk|aprs|dtmf|scope|agen|cw [audio]|rttytx [audio]|train|sstvtx [mode]|ncdxf|noise|pattern|ab|info|trap|ferrite|att|self [rot]|calc
import array, random, re
from emu import *
import manual as m
which = sys.argv[1] if len(sys.argv) > 1 else 'rtty'; arg = sys.argv[2] if len(sys.argv) > 2 else ''
random.seed(1); pi2 = 2 * math.pi; FS = 15997.02
par = lambda *z: 1 / sum(1 / v for v in z)
MU = lambda f: 800 / (1 + (f / 4e6) ** 2) - 1j * 800 * (f / 4e6) / (1 + (f / 4e6) ** 2)   # mix 43 like
L0 = .2e-9 * 9 * 12.7 * math.log(35.6 / 22.9)
Z = {'trap': lambda f: par(complex(pi2 * f * 2e-6 / 150, pi2 * f * 2e-6), 1 / (1j * pi2 * f * 64.4e-12)),
     'ferrite': lambda f: 1j * pi2 * f * L0 * MU(f), 'info': m.dipole}.get(which, lambda f: 50 + 0j)
e = m.new(Z); e.cfg('PAN_NSCANS', 1)
FILES = {}; cur = None
for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():
    t = y['st_info']['type']
    if t == 'STT_FILE': cur = y.name; continue
    if cur and cur.endswith(('page3.c', 'sstv.c') if which == 'sstvtx' else 'page3.c') and y['st_info']['bind'] == 'STB_LOCAL' and t in ('STT_FUNC', 'STT_OBJECT'): e.sym[y.name] = y['st_value']; e.size[y.name] = y['st_size']
txt = {}; seen = {}
def ui_text(q): txt[(q.r(1), q.r(2))] = q.cstr(q.r(3)); return 'real'
e.stub('UI_Text', ui_text); e.stub('UI_Begin', lambda q: txt.clear() or 'real')
def show(): return ' | '.join(txt[k] for k in sorted(txt, key=lambda p: (p[1], p[0])))
def keep(n='a'): return ('do', lambda q: seen.__setitem__(n, show()))
real = {'on': 0}
def gt(q):
    if q.where(q.u.reg_read(UC_ARM_REG_LR)) not in ('lcd_end', 'dma2d_run', 'LCD_DMA2D_Wait'): q.tick += 1
    return q.tick
e.stub('HAL_GetTick', gt); e.stub('DSP_Init', 0); e.stub('SND_Play', 0)
ACT, EX = ('tap', 440, 22), ('tap', 30, 22)
fld = lambda i, n: ('tap', int(6 + (i + .5) * (468 + 6) / n), 70)
# ---- sound for the microphones
snd = array.array('h'); ph = [0.0]
def tone(fs, ms, amp=6000, noise=300):
    global frac
    n = ms * FS / 1000 + frac; k = int(n); frac = n - k
    fs = fs if isinstance(fs, (list, tuple)) else [fs]
    while len(ph) < len(fs): ph.append(0.0)
    for _ in range(k):
        v = random.gauss(0, noise)
        for i, f in enumerate(fs): ph[i] += pi2 * f / FS; v += amp * math.sin(ph[i]) if f else 0
        snd.append(int(max(-32000, min(32000, v))))
frac = 0.0
N = 32768; pos = [0]
def mic(q):
    n = min(240, len(snd) - pos[0])
    if n <= 0:
        for _ in range(240): snd.append(int(random.gauss(0, 20)))
        n = 240
        if 'end' not in seen and which != 'self': seen['end'] = 1; q.cur = None; q.script = AFTER
    b = array.array('h', [v for v in snd[pos[0]:pos[0] + n] for _ in (0, 1)]).tobytes(); p = pos[0] * 2 % N; k = (N - p) * 2
    q.u.mem_write(q.sym['s_mic'] + p * 2, b[:k])
    if len(b) > k: q.u.mem_write(q.sym['s_mic'], b[k:])
    pos[0] += n; q.tick += 15; return pos[0] * 2 % N
e.stub('P3_MicPos', mic); e.stub('SND_MicStart', 1)
AFTER = [('idle', 60), keep(), ('shot', 'p3_' + which), EX, ('idle', 60)]
def run_mic(fn, first=()):
    e.call(fn, (), [('idle', 1)] + list(first) + [('idle', 10 ** 9)], tmo=110); a = seen['a']; print(which, '::', a); return a
MSG = 'CQ CQ DE SP9XYZ 599 73?'
num = lambda pat, a: [float(v) for v in re.search(pat, a).groups()]
near = lambda v, w, tol: abs(v - w) <= tol
LT = "\0E\nA SIU\rDRJNFCKTZLWHYPQOBG\1MXV\2"; FG = "\0003\n- '87\r$4',!:(5\")2#6019?&\1./;\2"
def baudot(s):
    r = [31]; fig = 0
    for c in s:
        t = FG if fig else LT
        if c not in t: fig ^= 1; r.append(27 if fig else 31); t = FG if fig else LT
        r.append(t.index(c))
        if c == ' ': fig = 0
    return r
# ---- stream output
out = array.array('h'); e.stub('SND_StreamRoom', lambda q: 480 if real['on'] else 0)
e.stub('SND_StreamStart', lambda q: real.update(on=1) or 0); e.stub('SND_StreamStop', lambda q: real.update(on=0) or 0)
e.stub('SND_StreamWrite', lambda q: out.frombytes(bytes(q.u.mem_read(q.r(0), 2 * q.r(1)))) or 0)
def level(x, f, fs=48000):
    n = len(x); w = [.5 - .5 * math.cos(pi2 * i / n) for i in range(n)]
    return 4 / n * math.hypot(sum(v * a * math.cos(pi2 * f * i / fs) for i, (v, a) in enumerate(zip(x, w))), sum(v * a * math.sin(pi2 * f * i / fs) for i, (v, a) in enumerate(zip(x, w)))) / 2
# ---- receiver
rx = {'lo': 0, 'n': 0, 'sig': lambda f: []}
e.stub('GEN_SetLOFreq', lambda q: rx.update(lo=q.r(0)) or 0); e.stub('GEN_Harmonic', 1)
def buf(q):
    n = q.r(1); b = array.array('h'); s = rx['sig'](rx['lo'] + 12000); g = [random.gauss(0, 1) for _ in range(256)]
    w = [(32768 * 10 ** ((a - 12.5) / 20), pi2 * (f - rx['lo']) / 48000) for a, f in s if f]; sg = next((a for a, f in s if not f), .5)
    for i in range(rx['n'], rx['n'] + n): b.append(int(round(sum(a * math.sin(k * i) for a, k in w) + sg * g[random.getrandbits(8)]))); b.append(0)
    rx['n'] += n; q.tick += n // 48; q.u.mem_write(q.r(0), b.tobytes()); return 0
e.stub('DSP_SampleBuf', buf); ok = False
if which == 'rtty':
    tone(2125, 400)
    for c in baudot('\r\n' + MSG + '\r\n'):
        for b in [0] + [c >> i & 1 for i in range(5)]: tone(2125 if b else 2295, 22)
        tone(2125, 33)
    tone(2125, 100); ok = MSG in run_mic('P3_RttyRx')
elif which == 'psk':
    src = open('../../Src/analyzer/window/page3.c').read(); V = [int(v, 16) for v in re.search(r's_vari\[128\] = \{(.*?)\}', src, re.S).group(1).split(',')]
    bits = [0] * 40 + [int(b) for c in 'cq de sp9xyz  Test 599 ' for b in bin(V[ord(c)])[2:] + '00'] + [1] * 12; a = 1; sym = 512 * FS / 16000; f0 = 1203.0
    n = int(sym * len(bits)); amp = [1]
    for b in bits: amp.append(amp[-1] if b else -amp[-1])
    for i in range(n):
        k, t = int(i / sym), i / sym % 1; c = amp[k] if amp[k] == amp[k + 1] else amp[k] * math.cos(math.pi * t); snd.append(int(6000 * c * math.sin(pi2 * f0 * i / FS) + random.gauss(0, 1500)))
    a = run_mic('P3_Psk31', [('idle', 45), ACT]); ok = 'de sp9xyz  Test 599' in a and near(num(r'(\S+) Hz  q', a)[0], f0, 1.5)
elif which == 'aprs':
    def call(s, last=0):
        c, _, i = s.partition('-'); return bytes(ord(x) << 1 for x in c.ljust(6)) + bytes([0x60 | int(i or 0) << 1 | last])
    f = call('APRS') + call('SP9XYZ-9') + call('WIDE1-1', 1) + b'\x03\xf0' + b'!5003.50N/01956.00E>Test ~~\xff'[:26]
    crc = 0xffff
    for b in f:
        crc ^= b
        for _ in range(8): crc = crc >> 1 ^ (0x8408 if crc & 1 else 0)
    crc ^= 0xffff; f += bytes([crc & 255, crc >> 8]); st = 1
    def bit(b):
        global st
        if not b: st ^= 1
        tone(1200 if st else 2200, 1000 / 1200, 6000, 600)
    tone(0, 100)
    for bad in (0, 1):                          # the second one has a wrong bit: must not be shown
        for _ in range(30): [bit(int(x)) for x in '01111110']
        ones = 0
        for k, b in enumerate(f):
            for i in range(8):
                v = b >> i & 1; v ^= bad and k == 30 and i == 0; bit(v); ones = ones + 1 if v else 0
                if ones == 5: bit(0); ones = 0
        for _ in range(3): [bit(int(x)) for x in '01111110']
        tone(0, 60)
    a = run_mic('P3_Aprs'); ok = 'Frames: 1' in a and 'SP9XYZ-9>APRS,WIDE1-1:!5003.50N/01956.00E>Test' in a
elif which == 'dtmf':
    R, C, K = (697, 770, 852, 941), (1209, 1336, 1477, 1633), '123A456B789C*0#D'; tone(0, 100)
    for c in '1105A9#D': i = K.index(c); tone((R[i // 4], C[i % 4]), 90, 4000); tone(0, 80)
    tone(1000, 300); a = run_mic('P3_Dtmf'); ok = '1105A9#D' in a
elif which == 'scope':
    for i in range(16000): snd.append(int(9000 * math.sin(pi2 * 440 * i / FS) + 900 * math.sin(pi2 * 880 * i / FS)))
    AFTER[0] = ('idle', 0); a = run_mic('P3_Scope'); ok = near(num(r'(\S+) Hz', a)[0], 440, .7) and near(num(r'THD (\S+)', a)[0], 10, .3)
elif which == 'agen':
    f2 = next(v for n, v in e.sym.items() if re.match(r'f2\.\d', n)); e.u.mem_write(f2, struct.pack('<d', 1900))
    e.call('P3_AudioGen', (), [('idle', 3), ACT, ('idle', 60), keep(), ('shot', 'p3_agen'), ACT, ('idle', 5), EX, ('idle', 60)], tmo=100)
    a = seen['a']; x = out[-9600:]; v = [float(z) for z in re.findall(r'\| (\d+\.\d)(?= \|)', a)][:2]
    print(a, 'levels', level(x, v[0]), level(x, v[1]), 'max', max(x), 'samples', len(out)); ok = v == [1000, 1900] and near(level(x, v[0]), level(x, v[1]), 60) and near(level(x, v[0]), .3 * .3 * 32767 / 4, 30) and max(x) < .3 * .3 * 32767 + 2
elif which in ('cw', 'rttytx'):
    ev = []; e.stub('si5351_Key', lambda q: ev.append((q.tick, q.r(0))) or 0); e.stub('GEN_SetClk2Freq', lambda q: ev.append((q.tick, q.r(0))) or 0)
    msg = b'CQ TEST 5' ; e.u.mem_write(e.sym['s_msg'], msg + b'\0')
    e.stub('HAL_GetTick', lambda q: setattr(q, 'tick', q.tick + (1 if q.where(q.u.reg_read(UC_ARM_REG_LR)) not in ('lcd_end', 'dma2d_run') else 0)) or q.tick)
    au = arg == 'audio'; pre = [fld(5, 6), ('idle', 4)] if au else []
    e.call('P3_CwBeacon' if which == 'cw' else 'P3_RttyTx', (), [('idle', 3)] + pre + [ACT, ('idle', 1100 if au and which == 'cw' else 900 if au else 200 if which == 'cw' else 420), keep(), ('shot', 'p3_' + which + arg), EX, ('idle', 60)], tmo=100)
    print(seen['a'], len(ev))
    if which == 'cw':
        nrf = len(ev)
        if au:                                 # the sound as key events, one tick = 1 ms
            env = [max(map(abs, out[i:i + 48])) > 1475 for i in range(0, len(out), 48)]; on = out[next(i for i, v in enumerate(env) if v) * 48 + 480:][:4000]
            ev = [(0, 700), (0, 0)] + [(i, int(v)) for i, v in enumerate(env) if i == 0 or v != env[i - 1]] + [(len(env) + 999, 0)]
            print('tone 700 Hz', level(on, 700), '900 Hz', level(on, 900), 'max', max(out), 'S2 events', nrf); good = nrf == 0 and level(on, 700) > 10 * level(on, 900) and max(out) < 2950
        f0 = ev[0][1]; k = [x for x in ev[2:]]; s = ''; g = ''; A = {v: c for c, v in zip('CQTES5', ('-.-.', '--.-', '-', '.', '...', '.....'))}
        for (t0, v), (t1, _) in zip(k, k[1:]):
            u = (t1 - t0) / 100
            if v: g += '-' if u > 2 else '.'
            elif u > 2: s += A.get(g, '?') + (' ' if u > 5 else ''); g = ''
        s += A.get(g, '?'); print(repr(s), f0); ok = s.startswith('CQ TEST 5') and (good if au else f0 == 14060000)
    elif au:                                   # the RTTY receiver of the analyzer reads the sound
        print('samples', len(out), 'max', max(out), 'S2 events', len(ev)); good = not ev and max(out) < 2950 and 'Sent' in seen['a']
        snd.extend([0] * 3000); k = 48000 / FS; n = int((len(out) - 4) / k)
        for i in range(n): j = i * k; q = int(j); snd.append(int(out[q] + (out[q + 1] - out[q]) * (j - q)) * 2 + int(random.gauss(0, 200)))
        del seen['a']; txt.clear(); a = run_mic('P3_RttyRx'); ok = good and 'CQ TEST 5' in a and 'RYRYRYRY' in a
    else:
        t0, fm = ev[0]; at = [(t, f == fm) for t, f in ev]; val = lambda t: [v for u, v in at if u <= t][-1]; r = ''; fig = 0; i = 1
        while i < len(at):
            t, v = at[i]
            if v: i += 1; continue
            c = sum(val(t + 22 * (b + 1.5)) << b for b in range(5)); fig = 1 if c == 27 else (0 if c == 31 else fig); r += (FG if fig else LT)[c]; fig = fig and c != 4
            while i < len(at) and at[i][0] < t + 22 * 6.5: i += 1
        r = re.sub('[\1\2]', '', r); print(repr(r), sorted({f for _, f in ev})); ok = r == '\r\nRYRYRYRY CQ TEST 5\r\n' and {f for _, f in ev} >= {14080000, 14079830}
elif which == 'train':
    got = []
    MO = {'K': '-.-', 'M': '--', 'R': '.-.', 'S': '...', 'U': '..-'}
    def listen(q):
        import itertools
        dot = 48000 * 1.2 / 18; b = 240; env = [max(map(abs, out[i:i + b])) > 1500 for i in range(0, len(out), b)]; g = ''
        for v, r in itertools.groupby(env): n = len(list(r)) * b / dot; g += ('-' if n > 2 else '.') if v and n > .5 else ''
        c = next((c for c, p in MO.items() if p == g), '?'); lab = [txt.get(k) for k in sorted(txt) if len(txt[k]) == 1]
        got.append((c, g)); names = [q.cstr(q.r32(q.var('s_f') + 2 * F_SZ + i * F_SZ))[:1] for i in range(4)]; print(c, g, names); i = names.index(c); q.script.insert(0, fld(2 + i, 6)); del out[:]
    F_SZ = 48
    e.call('P3_CwTrainer', (), [('idle', 150), ('do', listen), ('idle', 40), keep('r'), ('idle', 260), ('do', listen), ('idle', 40), keep(), ('shot', 'p3_train'), EX, ('idle', 60)], tmo=100)
    print(seen); ok = 'Right!' in seen['r'] and '2 of 2' in seen['a']
elif which == 'ncdxf':
    e.var('RTCpresent', 1)
    def gtime(q): q.w32(q.r(0), 1201); q.u.mem_write(q.r(1), b'\x07'); return 0       # 12:01:07 -> 67 s: slot 6
    e.stub('getTime', gtime); rx['sig'] = lambda f: [(-80, f)]
    e.call('P3_Ncdxf', (), [('idle', 8), keep(), ('shot', 'p3_ncdxf'), fld(0, 3), ('idle', 3), keep('b'), fld(1, 3), ('idle', 2), keep('s'), EX, ('idle', 60)], tmo=110)
    print(seen); ok = 'JA2IGY  Japan' in seen['a'] and near(num(r'Japan \| (\S+) dBm', seen['a'])[0], -80, 1) and '1:0' in seen['a'] and 'VK6RBP  Australia' in seen['b'] and re.search(r'1:00 of', seen['s'])
elif which == 'noise':
    rx['sig'] = lambda f: [(200 if f < 5e6 else 4, 0)] + ([(-50, f)] if f % 7 == 0 else [])
    e.stub('GetLower', lambda q: [1810000, 3500000, 7000000, 14000000, 50000000, 0][min(q.r(0), 5)]); e.stub('GetUpper', lambda q: [2000000, 3800000, 7200000, 14350000, 52000000, 0][min(q.r(0), 5)])
    e.call('P3_BandNoise', (), [('idle', 3), ACT, ('idle', 300), keep(), ('shot', 'p3_noise'), EX, ('idle', 60)], tmo=110); a = seen['a']; print(a)
    v = [float(x) for x in re.findall(r'(\S+) dBm', a)]; ok = len(v) == 5 and near(v[0] - v[2], 20 * math.log10(50), 1.5) and near(v[0], v[1], 1)
elif which in ('pattern', 'ab'):
    k = {'n': 0}; pat = lambda a: -40 + 20 * math.log10(max(math.cos(math.radians(a) / 2) ** 2, .05))
    rx['sig'] = lambda f: [((pat(k['n'] * 15 - 45) if which == 'pattern' else (-40 if k['n'] % 2 == 0 else -43)), f)]
    nx = ('do', lambda q: k.update(n=k['n'] + 1))
    if which == 'pattern': sc = sum([[ACT, ('idle', 3), nx] for _ in range(24)], []); e.call('P3_Pattern', (), [('idle', 3)] + sc + [keep(), ('shot', 'p3_pattern'), EX, ('idle', 60)], tmo=115)
    else: e.call('P3_AbTest', (), [('idle', 3)] + sum([[fld(1 + i % 2, 4), ('idle', 45), nx] for i in range(4)], []) + [keep(), ('shot', 'p3_ab'), EX, ('idle', 60)], tmo=115)
    a = seen['a']; print(a); ok = ('Strongest | 45 deg' in a and near(num(r'back \| (\S+) dB', a)[0], 26, .5) and near(num(r'-3 dB \| (\S+) deg', a)[0], 131, 4)) if which == 'pattern' else 'A is better by 3.0 dB' in a and near(num(r'Antenna A \| (\S+)', a)[0], -40, .4)
elif which == 'sstvtx':
    MD = ['r36', 'r72', 'm1', 'm2', 's1', 's2', 'sdx', 'pd50', 'pd90', 'pd120']; md = arg or 'm2'; k = MD.index(md)
    e.stub('SDRH_free', 0); st = {}
    LINES = 13; sec = {'r36': .15, 'r72': .3, 'm1': .4464, 'm2': .2268, 's1': .4282, 's2': .2777, 'pd50': .3882, 'pd120': .5085}[md] * LINES + 1.1
    def feed(q):
        if len(out) >= sec * 48000 and 'end' not in seen: seen['end'] = 1; seen['img'] = bytes(q.u.mem_read(q.var('s_img'), 800 * 616 * 3)); q.cur = None; q.script = [keep(), ('shot', 'p3_sstvtx'), EX, ('idle', 60)]
        return 4800 if real['on'] else 0
    e.stub('SND_StreamRoom', feed)
    e.call('SSTV_Tx', (), [('idle', 3)] + sum([[fld(0, 3), ('idle', 2)] for _ in range((k - 2) % 18)], []) + [ACT, ('idle', 10 ** 9)], tmo=60)
    print(seen['a']); x = [0] * 1500 + [(out[i - 1] + out[i] * 2 + out[i + 1]) // 4 for i in range(3, len(out) - 1, 3)] + [0] * 400    # 48 -> 16 kHz
    r = Emu(); r.init(0); cur = None
    for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():
        if y['st_info']['type'] == 'STT_FILE': cur = y.name
        elif cur and cur.endswith('sstv.c') and y['st_info']['bind'] == 'STB_LOCAL' and y['st_info']['type'] in ('STT_FUNC', 'STT_OBJECT'): r.sym[y.name] = y['st_value']; r.size[y.name] = y['st_size']
    p = [0]; res = {}
    def dma(q):
        n = min(256, len(x) - p[0])
        if n <= 0:
            if not res: M = q.var('s_m'); res.update(name=q.cstr(q.r32(M)), w=struct.unpack('<H', q.u.mem_read(M + 6, 2))[0], line=q.var('s_line'), img=bytes(q.u.mem_read(q.var('s_img'), 800 * 616 * 3))); raise Done()
            return 0
        o = p[0] * 2 % 49152; b = array.array('h', [v for v in x[p[0]:p[0] + n] for _ in (0, 1)]).tobytes(); c = (49152 - o) * 2; q.u.mem_write(q.sym['s_dma'] + o * 2, b[:c]); len(b) > c and q.u.mem_write(q.sym['s_dma'], b[c:]); p[0] += n; q.tick += 16; return p[0] * 2 % 49152
    r.stub('dma_write_pos', dma); r.stub('SND_MicStart', 1); r.stub('HAL_GetTick', lambda q: q.tick); r.call('SSTV_Proc', (), [('idle', 10 ** 9)], tmo=50)
    w = res['w']; d = []
    for y in range(2, 9):
        for c in range(8):
            for u in (.4, .5, .6): i = (y * w + int((c + u) * w / 8)) * 3; d += [abs(a - b) for a, b in zip(seen['img'][i:i + 3], res['img'][i:i + 3])]
    print(res['name'], 'lines', res['line'], 'colour error max', max(d), 'mean', sum(d) / len(d)); ok = max(d) < 14 and res['line'] >= 11
elif which == 'info':
    e.call('P3_BandInfo', (), [('idle', 3), ACT, ('idle', 10), keep(), ('shot', 'p3_info'), EX, ('idle', 60)], tmo=60); a = seen['a']; print(a); ok = '14.0740 MHz | SWR 1.' in a and '14.1000 MHz' in a
elif which == 'trap':
    e.call('P3_Trap', (), [('idle', 3), ACT, ('idle', 400), keep(), ('shot', 'p3_trap'), EX, ('idle', 60)], tmo=100); a = seen['a']; print(a); f0 = 1 / (pi2 * math.sqrt(2e-6 * 64.4e-12)) / 1e6
    ok = near(num(r'Resonance (\S+)', a)[0], f0, .01) and near(num(r'L (\S+) uH', a)[0], 2, .03) and near(num(r'C (\S+) pF', a)[0], 64.4, 1) and near(num(r'Q (\d+)', a)[0], 150, 8)
elif which == 'ferrite':
    e.call('P3_Ferrite', (), [('idle', 3), ACT, ('idle', 200), keep(), ('shot', 'p3_ferrite'), EX, ('idle', 60)], tmo=100); a = seen['a']; print(a); ok = 'mix 43' in a and near(num(r'above (\S+) MHz', a)[0], 4, .6)
elif which == 'att':
    e.stub('OSL_IsTXCorrLoaded', 1); e.stub('OSL_HasTXAttenuator', 1); e.stub('CalcBin107', lambda q: 10.12 + q.r(0) * 1e-10)
    e.call('P3_Attenuator', (), [('idle', 3), ACT, ('idle', 200), keep(), ('shot', 'p3_att'), EX, ('idle', 60)], tmo=100); a = seen['a']; print(a); ok = near(num(r'(\S+) dB \|', a)[0], 10.13, .01) and '10 dB pad +0.13' in a
elif which == 'self':
    for i in range(16000): snd.append(int(random.gauss(0, 200)))
    rot = arg == 'rot'; Y = lambda y: 271 - y if rot else y; T0 = lambda x, y: ('tap', 479 - x if rot else x, Y(y))
    if rot: e.stub('LCD_Get_Orientation', 1); e.var('s_orient', 1, '<b')
    cube = []
    def slow(q):                               # a frame of the cube = 17 ms, nothing else takes time meanwhile
        if q.where(q.u.reg_read(UC_ARM_REG_LR)) == 'CUBE_Fps':
            if cube: q.tick += 17
            cube.append(q.tick)
            if len(cube) == 60: q.shot('p3_self cube')
        elif not cube or q.tick - cube[0] >= 2000: q.tick += 1
        return q.tick
    e.stub('HAL_GetTick', slow); e.u.mem_write(0x2004FF00, b'http://192.168.1.77\0'); e.stub('NET_StatusText', 0x2004FF00)
    lines = []; e.stub('UI_Text', lambda q: lines.append(q.cstr(q.r(3))) or 'real')                               # the list is drawn before the window
    off = []; note = ('do', lambda q: off.append(q.var('s_list_off', None, '<f')))
    pic = lambda n: [('shot', n)]
    move = lambda a, b, st: [('press', 200, Y(y)) for y in range(a, b, st) for _ in range(14)]
    e.call('P3_SelfTest', (), [('idle', 3), T0(440, 22), ('idle', 20), note, keep()] + pic('p3_self') + move(230, 130, -4) + [note] + pic('p3_self half') + move(134, 133, -1) * 20 + [note, ('idle', 400), note]
           + move(230, 60, -12) + [('idle', 700), note] + pic('p3_self2') + move(70, 250, 12) + [('idle', 700), note] + pic('p3_self again') + move(230, 60, -12) + [('idle', 5), T0(30, 22), ('idle', 60)], tmo=100)
    print('cube without texts', not any('laude' in x or 'fps' in x for x in lines), 'calls', len(cube)); a = ' | '.join(lines); im = dict(e.shots); print(a, off)
    def part(d, y0, y1): d = bytes(b for i in range(W * H - 1, -1, -1) for b in d[i * 3:i * 3 + 3]) if rot else d; return [d[(y * W + 8) * 3:(y * W + 470) * 3] for y in range(y0, y1)]
    k = round(off[1]); same = part(im['p3_self half'], 47, 47 + 225 - k) == part(im['p3_self'], 47 + k, 272)                    # the list has moved by whole rows
    cont = im['p3_self again'] == im['p3_self'] and off[0] == 0 and 40 < k < 119 and off[2] == off[3] and off[4] == 119 and off[5] == 0
    print('shift', k, 'same rows', same, 'positions right', cont, 'left the window', e.var('s_list') == 0)
    ok = 'error 4' in a and '120 mV' in a and 'working' in a and '16 kB written and read' in a and 'Generator and detector | OK' in a and '192.168.1.77' in a and re.search(r'5\d\.\d frames', a) and re.search(r'Free RAM \| OK \| \d+ of 320', a) and same and cont and e.var('s_list') == 0
elif which == 'calc':
    B = lambda i: ('tap', 120 + i % 2 * 234, 72 + i // 2 * 43); sc = [('idle', 3), ('shot', 'p3_calc')]
    for i in range(10): sc += [B(i), ('idle', 3), keep('c%d' % i), ('shot', 'p3_calc%d' % i), EX, ('idle', 3)]
    e.call('P3_Calc', (), sc + [EX, ('idle', 60)], tmo=100); c = [seen['c%d' % i] for i in range(10)]; print('\n'.join(c))
    g = math.sqrt(.04); fc = 7.3e6; b = math.sinh(math.log(1 / math.tanh(.1 / 17.37)) / 10); C1 = 2 * math.sin(math.pi / 10) / b / (pi2 * fc * 50) * 1e12
    T = [near(num(r'Dipole \| (\S+) m', c[0])[0], 299.792458 / 14.2 / 2 * .95, .002), '36.99 dBm' in c[1] and '15.81 V rms' in c[1], near(num(r'SWR \| (\S+)', c[2])[0], 1.5, .001), '37.35 Ohm' in c[3] and '150.48 Ohm' in c[3] and '16.61 Ohm' in c[3] and '66.93 Ohm' in c[3],
         near(num(r'C1 ground \| (\S+) pF', c[4])[0], C1, .2), '15.9155 MHz' in c[5], near(num(r'Inductance \| (\S+)', c[6])[0], 25 ** 2 * 144 / (457.2 * 25 + 1016 * 30), .002), near(num(r'capacitor \| (\S+) pF', c[7])[0], 1 / ((pi2 * 14.2e6) ** 2 * 4e-7 * math.pi / 2 * (math.log(8 / .022) - 2)) * 1e12, .2),
         near(num(r'Together \| (\S+)', c[8])[0], 1.196, .006), near(num(r'Distance \| (\S+) km', c[9])[0], 6900, 200) and near(num(r'Direction \| (\S+)', c[9])[0], 302, 4)]
    print(T, C1); ok = all(T)
e.sheet(T + '/o/t75_%s.png' % (which + arg), 2) if which != 'calc' else e.sheet(os.path.dirname(os.path.abspath(__file__)) + '/o/t75_calc.png', 3)
print('RESULT', 'OK' if ok else 'FAIL')
