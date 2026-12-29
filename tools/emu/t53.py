# OSL calibration window shows the measurement quality during a scan:
# frequency, block-to-block spread of V/I and phase, codec input min/max
# (current point and worst of the scan; red when close to clipping).
# The codec delivers a fs/4 IQ tone with noise; V close to full scale.
import os, re, struct, random
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
T = os.path.dirname(os.path.abspath(__file__))

e = Emu(); e.init(0); e.shots = []
for n in ('GEN_Harmonic', 'GEN_Scans'):           # blocks per point by the harmonic (fundamental: N - 6)
    e.h[n] = lambda q: 'real'
cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
cfg('BAND_FMAX', 150000000); cfg('OSL_SELECTED', 0); cfg('OSL_NSCANS', 9)
rnd = random.Random(1)
AI, AV = 9000, 32300                          # I and V amplitude (V almost clipping)
def sai(q):                                   # HAL_SAI_Receive(h, buf, words, tmo)
    words = q.r(2); out = []
    for n in range(words // 2):
        k = n % 4
        ci, si = ((1, 0), (0, 1), (-1, 0), (0, -1))[k]
        i = int(AI * (0.8 * ci + 0.6 * si)) + rnd.randint(-60, 60)
        v = int(AV * ci) + rnd.randint(-300, 300)
        out += [max(-32768, min(32767, i)), max(-32768, min(32767, v))]
    q.u.mem_write(q.r(1), struct.pack('<%dh' % len(out), *out)); return 0
e.stub('HAL_SAI_Receive', sai)
F = [0]                                       # the synthesizer frequency
e.stub('GEN_SetMeasurementFreq', lambda q: F.__setitem__(0, q.r(0)) or 0)
e.stub('GEN_GetLastFreq', lambda q: F[0])
def mid(q):                                   # a frame in the middle of the Short scan
    if q.r(0) == 50 and not any(n == 'Short at 50 %' for n, _ in e.shots):
        e.shots.append(('Short at 50 %', e.img()))
    return 'real'
e.stub('progress_cb', mid)
HW = [1]; W = [0]                             # HW calibration loaded; WARNING calls
e.stub('OSL_IsErrCorrLoaded', lambda q: HW[0])
def warn(q):
    W[0] += 1; return 'real'
e.stub('WARNING', warn)
e.call('OSL_CalWnd', (), [('idle', 3), ('shot', 'before'), ('tap', 240, 52 + 26), ('idle', 3000), ('shot', 'after Short'),
                          ('tap', 30, 22), ('idle', 5)], tmo=1200)
sp, ph = e.var('dbg_spread', f='<f'), e.var('dbg_phsd', f='<f')
mn = struct.unpack('<2h', e.u.mem_read(e.sym['dbg_min'], 4)); mx = struct.unpack('<2h', e.u.mem_read(e.sym['dbg_max'], 4))
print('spread %.4f%% phase %.4f deg  I %d..%d  V %d..%d' % (sp * 100, ph, mn[0], mx[0], mn[1], mx[1]))
ok = 0 < sp < 0.05 and 0 < ph < 2 and mx[1] > 32000 and -11000 < mn[0] < -7000
# Cancel / Back during a scan: stops at once, back out of the window
cnt = [0]
e.stub('GEN_SetMeasurementFreq', lambda q: (F.__setitem__(0, q.r(0)), cnt.__setitem__(0, cnt[0] + (q.r(0) != 0))) and 0)
e.call('OSL_CalWnd', (), [('idle', 3), ('tap', 240, 52 + 26), ('idle', 20), ('shot', 'Short running'), ('tap', 30, 22), ('idle', 400)], tmo=1200)
nosl = cnt[0]
cnt[0] = 0
e.call('OSL_CalErrCorr', (), [('idle', 3), ('tap', 240, 52 + 84 + 33), ('idle', 20), ('shot', 'HW running'), ('tap', 30, 22), ('idle', 400)], tmo=1200)
nhw = cnt[0]
print('points before Cancel: OSL %d, HW %d (of 1500)' % (nosl, nhw))
ok = ok and 0 < nosl < 200 and 0 < nhw < 200
# without the HW calibration: a warning first, OK leads to the OSL window
nw = W[0]; HW[0] = 0; cnt[0] = 0
e.call('OSL_CalWnd', (), [('idle', 5), ('shot', 'no HW calibration'), ('tap', 240, 204), ('idle', 10), ('shot', 'after OK'),
                          ('tap', 240, 52 + 26), ('idle', 20), ('tap', 30, 22), ('idle', 400)], tmo=1200)
print('warnings: HW loaded %d, not loaded %d; points after OK %d' % (nw, W[0] - nw, cnt[0]))
ok = ok and nw == 0 and W[0] == 1 and cnt[0] > 0
e.sheet(os.path.join(T, 'o', 't53.png'), 1)
print('RESULT', 'OK' if ok else 'FAIL')
