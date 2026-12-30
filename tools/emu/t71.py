# SDR RX with synthetic signals on the codec: sound of every mode, side band suppression, level, tuning by touch, the output ring.
#   python t71.py AM|USB|LSB|CW|FM|NOISE|RING     NOISE: FM without a signal, the squelch must stay closed
from emu import *
import manual as m, array, random
which = sys.argv[1] if len(sys.argv) > 1 else 'AM'
random.seed(1)
e = m.new(); FS = 48000
cur = None
for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():     # statics of sdr.c and sound.c, the names repeat
    t = y['st_info']['type']
    if t == 'STT_FILE': cur = y.name; continue
    if cur and cur.endswith('sdr.c' if which != 'RING' else 'sound.c') and y['st_info']['bind'] == 'STB_LOCAL' and t in ('STT_FUNC', 'STT_OBJECT'): e.sym[y.name] = y['st_value']
if which == 'RING':
    CR1, CR, NDTR, M0AR = 0x40015C04, 0x40026470, 0x40026474, 0x4002647C; RING = 16384
    def pos(frame): e.w32(NDTR, (RING - frame) * 2)
    e.var('s_ready', 1); e.w32(CR1, 1 << 16); e.w32(M0AR, e.sym['s_buf']); e.w32(CR, 0)
    e.call('SND_StreamStart', (), [], quiet=True)
    ok = e.var('s_stream') == 1 and e.r32(M0AR) == e.sym['s_ring'] and e.r32(NDTR) == RING * 2 and e.r32(CR) & 0x101 == 0x101
    B = 0x2004F000; e.u.mem_write(B, array.array('h', range(1, 257)).tobytes()); w = []
    r = 0
    for k in range(200):                         # reader and writer at the same speed, the reader jumps by 30 ms sometimes
        e.call('SND_StreamWrite', (B, 256), [], quiet=True); r = (r + 256) % RING; pos(r); w.append((e.var('s_wpos') - r) % RING)
    ok &= set(w) == {RING // 2}
    s = array.array('h', bytes(e.u.mem_read(e.sym['s_ring'], RING * 4))); p = (e.var('s_wpos') - 256) % RING
    ok &= list(s[2 * p:2 * p + 512]) == [v for v in range(1, 257) for _ in (0, 1)]
    r = (e.var('s_wpos') + 3000) % RING; pos(r)   # the writer was late by more than the lead
    e.call('SND_StreamWrite', (B, 256), [], quiet=True); lead = (e.var('s_wpos') - r) % RING
    ok &= lead == RING // 2 + 256
    e.call('SND_Play', (0,), [], quiet=True); ok &= e.r32(M0AR) == e.sym['s_ring']   # a click does not take the ring over
    e.call('SND_StreamStop', (), [], quiet=True); ok &= e.var('s_stream') == 0 and e.r32(M0AR) != e.sym['s_ring']
    print('lead', set(w), 'after a gap', lead); print('RESULT', 'OK' if ok else 'FAIL'); sys.exit()
F = 14200000; D = {'n': 0, 'lo': 0, 'los': []}
# amplitude in dBFS, frequency: AM broadcast on F, a carrier 1 kHz above and one 1.6 kHz below, CW on F
SIG = {'AM': [(-30, F), (-42, F + 1000), (-42, F - 1000)], 'USB': [(-40, F + 1000), (-40, F - 1600)], 'LSB': [(-40, F + 1000), (-40, F - 1600)], 'CW': [(-40, F), (-40, F + 1500)], 'FM': [(-40, F + 1500)], 'NOISE': []}[which]
FM = which in ('FM', 'NOISE'); SG = 60 if FM else 3    # noise; FM: 1 kHz, 2.5 kHz deviation, 1.5 kHz off tune
SIG = SIG + ([] if which == 'NOISE' else [(-50, F + (11500 if FM else 7000))])
WANT = {'AM': 1000, 'USB': 1000, 'LSB': 1600, 'CW': 700, 'FM': 1000, 'NOISE': 1000}[which]; REJ = {'AM': 7000, 'USB': 1600, 'LSB': 1000, 'CW': 2200, 'FM': 2000, 'NOISE': 2000}[which]
N = 49152
def dma(q):
    n = 720; b = array.array('h'); w = [(32768 * 10 ** (a / 20), 2 * math.pi * (f - D['lo']) / FS) for a, f in SIG]
    for i in range(D['n'], D['n'] + n):
        v = int(sum(a * math.sin(k * i + (2.5 * math.sin(2 * math.pi * 1000 * i / FS) if FM and j == 0 else 0)) for j, (a, k) in enumerate(w)) + random.gauss(0, SG)); b.append(v); b.append(0)
    p = (D['n'] * 2) % N; o = b.tobytes(); k = (N - p) * 2
    q.u.mem_write(q.sym['SPEC_dma'] + p * 2, o[:k]); q.u.mem_write(q.sym['SPEC_dma'], o[k:]) if len(o) > k else 0
    D['n'] += n; q.tick += 15; return (D['n'] * 2) % N
def lo(q): D['lo'] = q.r(0); D['los'].append(q.r(0)); return 0
out = array.array('h')
e.stub('dma_write_pos', dma); e.stub('SPEC_DmaPos', dma); e.stub('GEN_SetLOFreq', lo)
e.stub('SND_StreamStart', 0); e.stub('SND_StreamStop', 0); e.stub('DSP_Init', 0)
def snd(q): out.frombytes(bytes(q.u.mem_read(q.r(0), 2 * q.r(1)))) if q.r(1) else None; return 0
e.stub('SND_StreamWrite', snd)
def gt(q):                                      # the drawing loops do not count as time
    if q.where(q.u.reg_read(UC_ARM_REG_LR)) not in ('lcd_end', 'dma2d_run', 'LCD_DMA2D_Wait'): q.tick += 1
    return q.tick
e.stub('HAL_GetTick', gt)
e.cfg('MEAS_F', F)
mode = ['AM', 'USB', 'LSB', 'CW', 'FM'].index('FM' if FM else which); res = {}
def grab(q): res['a'] = list(out[-12000:])
sc = [('idle', 4)] + [('tap', 300, 18), ('idle', 3)] * mode + [('idle', 700 if which == 'AM' else 40), ('do', grab), ('shot', 'sdr_rx' if which == 'AM' else which)]
sc += [('tap', 380, 200), ('idle', 8), ('do', lambda q: res.update(f=q.var('s_f'))), ('shot', 'tuned +7 kHz'), ('tap', 82, 18, 2), ('idle', 3), ('do', lambda q: res.update(g=q.var('s_f'))), ('idle', 3)]
def loud(n): return ('do', lambda q: res.__setitem__(n, max(map(abs, out[-3000:]))))
if which == 'NOISE': sc += [('tap', 313, 18), ('idle', 3)] * 3 + [('idle', 25), loud('sq0'), ('shot', 'SQ 0'), ('tap', 313, 18), ('idle', 60), loud('sq1')]   # SQ 3 -> 0 (open) -> 1
get = lambda: struct.unpack('<I', bytes(e.u.mem_read(e.sym['g_cfg_array'] + 4 * m.P('SDR_F'), 4)))[0]
if which == 'LSB': sc += [('do', lambda q: res.update(c0=get())), ('idle', 130), ('do', lambda q: res.update(c1=get()))]   # stored 3 s after the last change
sc += [('tap', 25, 18), ('idle', 3)]
e.call('SDR_Proc', (), sc, tmo=110)
def tone(x, f):
    n = len(x); w = [0.5 - 0.5 * math.cos(2 * math.pi * i / n) for i in range(n)]
    c = sum(v * a * math.cos(2 * math.pi * f * i / FS) for i, (v, a) in enumerate(zip(x, w))); s = sum(v * a * math.sin(2 * math.pi * f * i / FS) for i, (v, a) in enumerate(zip(x, w)))
    return 20 * math.log10(4 * math.hypot(c, s) / n + 1e-3)
a = res['a']; want, rej, img = tone(a, WANT), tone(a, REJ), tone(a, 12000 - WANT)
print(which, 'sound', len(out), 'of', D['n'], 'samples; wanted %d Hz %.1f dB, other %d Hz %.1f dB, image %.1f dB' % (WANT, want, REJ, rej, img), 'max', max(a), 'LO', D['los'], 'f', res['f'], res['g'])
ok = want > 45 and want - rej > 40 and want - img > 40 and abs(len(out) - D['n']) < 3000 and D['los'][0] == F - 12000 and res['f'] == F + 7000 and res['g'] == F + 7000 - (12500 if FM else 100) and max(a) < 32000
if which == 'NOISE': print('squelch 0, 1:', res['sq0'], res['sq1']); ok = max(map(abs, a)) < 20 and res['sq0'] > 200 and res['sq1'] < 20
if which == 'FM': ok = want > 45 and want - rej > 25 and res['f'] == F + 7000 and res['g'] == F - 5500
if which == 'LSB':
    e.cfg('SDR_F', 7100000); e.call('SDR_Proc', (), [('idle', 4), ('do', lambda q: res.update(s=q.var('s_f'))), ('tap', 25, 18), ('idle', 3)], tmo=60)
    print('stored', res['c0'], res['c1'], 'started with', res['s']); ok = ok and res['c0'] == 0 and res['c1'] == res['g'] and res['s'] == 7100000
e.sheet(T + '/o/t71_%s.png' % which, 2)
print('RESULT', 'OK' if ok else 'FAIL')
