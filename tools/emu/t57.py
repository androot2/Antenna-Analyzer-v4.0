# 1) HW correction (OSL_CorrectErr) below 150 MHz: the bracket bug made it a no-op there.
# 2) OSL_CubicInterpolation is exact for a cubic; OSL_CorrectZ with "Cubic interp" On is
#    more accurate than the parabola on error terms that turn fast between grid points.
# 3) Off gives the old parabola result.
import os, re, struct, cmath
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
e = Emu(); e.init(0)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-50s %-34s %s' % (name, info, 'OK' if good else 'FAIL'))
cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
f32 = lambda v: struct.unpack('<I', struct.pack('<f', v))[0]
rf = lambda r: struct.unpack('<f', struct.pack('<I', e.u.reg_read(r)))[0]
import unicorn.arm_const as A
S = [getattr(A, 'UC_ARM_REG_S%d' % k) for k in range(16)]
FMAX = 450000000
cfg('BAND_FMAX', FMAX); cfg('BAND_FMIN', 100000); cfg('OSL_SELECTED', 0)
check('Cubic interp default On', e.r32(e.sym['g_cfg_array'] + 4 * P('CUBIC')) == 1)

# 1) HW correction at 14.05 MHz: mag0/phase0 of points idx, idx+1 interpolated
EC = e.sym['osl_errCorr']; idx = (14050000 - 100000) // 100000
for j, (m, p) in ((idx, (2.0, 0.1)), (idx + 1, (3.0, 0.3))):
    e.u.mem_write(EC + 8 * j, struct.pack('<ff', m, p))
e.w32(e.sym['osl_err_loaded'], 1)
buf = e.sym['s_lv']
e.u.mem_write(buf, struct.pack('<ff', 1.0, 1.0))
e.call('OSL_CorrectErr', (14050000, buf, buf + 4), quiet=True)
mag, ph = struct.unpack('<ff', bytes(e.u.mem_read(buf, 8)))
check('HW correction below 150 MHz applied', abs(mag - 2.5) < 1e-4 and abs(ph - 0.8) < 1e-4, 'mag %.4f ph %.4f' % (mag, ph))
e.w32(e.sym['osl_err_loaded'], 0)

# 2a) cubic exactness: y = (1+2j) t^3 - t + 0.5j at t = -1, 0, 1, 2
y = lambda t: (1 + 2j) * t ** 3 - t + 0.5j
for k, t in enumerate((-1, 0, 1, 2)):
    e.u.reg_write(S[2 * k], f32(y(t).real)); e.u.reg_write(S[2 * k + 1], f32(y(t).imag))
e.u.reg_write(S[8], f32(0.3))
e.call('OSL_CubicInterpolation', quiet=True)
got = complex(rf(S[0]), rf(S[1]))
check('cubic exact for a cubic (t = 0.3)', abs(got - y(0.3)) < 1e-5, '%s vs %s' % (got, y(0.3)))

# 2b) OSL with fast turning error terms (tracking turns 360 deg every 3 MHz)
G = lambda z: (z - 50) / (z + 50); Z = lambda g: 50 * (1 + g) / (1 - g)
def fixture(f):
    e00 = 0.05 * cmath.exp(-2j * cmath.pi * f / 5e6)
    e11 = 0.1 - 0.05j
    trk = 0.9 * cmath.exp(-2j * cmath.pi * f / 3e6)
    return e00, e11, trk
def measured(f, z):
    e00, e11, trk = fixture(f); g = G(z)
    return Z(e00 + trk * g / (1 - e11 * g))
st = {'f': 0, 'z': 50}
def dsp_measure(q): st['f'] = q.r(0); return 0
e.stub('DSP_Measure', dsp_measure)
e.stub('DSP_MeasuredZ', lambda q: complex(measured(st['f'], st['z'])))
for name, z in (('OSL_ScanShort', 5), ('OSL_ScanLoad', 50), ('OSL_ScanOpen', 500)):
    st['z'] = z; e.call(name, (0,), tmo=600, quiet=True)
e.call('OSL_Calculate', tmo=600, quiet=True)
def correct(f, zm):
    e.u.reg_write(S[0], f32(zm.real)); e.u.reg_write(S[1], f32(zm.imag))
    e.call('OSL_CorrectZ', (f,), quiet=True)
    return complex(rf(S[0]), rf(S[1]))
def worst():
    w = 0
    for f in (1050000, 14030000, 14070000, 50150000, 200150000, 300250000, 440100000):
        zt = 25 + 40j
        w = max(w, abs(correct(f, measured(f, zt)) - zt) / abs(zt))
    return w
wc = worst(); cfg('CUBIC', 0); wp = worst(); cfg('CUBIC', 1)
check('cubic more accurate than parabola', wc < wp / 3, 'cubic %.4f%%  parabola %.4f%%' % (wc * 100, wp * 100))
check('cubic error small', wc < 0.005, '%.4f%%' % (wc * 100))

# 3) FAST sweep (ScanRXFast, step 8): columns between measured points vs the true curve
F = [0]
def zres(f):                                     # antenna resonance near 14.1 MHz
    d = (f / 1e6 - 14.1) / 0.15
    return complex(50 + 30 * d * d / (1 + d * d), 60 * d / (1 + 0.3 * d * d))
e.stub('DSP_Measure', lambda q: F.__setitem__(0, q.r(0)) or 0)
e.stub('DSP_MeasuredZ', lambda q: zres(F[0]))
e.stub('RedrawWindow', 0)
e.w32(e.sym['f1'], 13000000)
def fast_err():
    e.w32(e.sym['isMeasured'], 0); e.w32(e.sym['genRunning'], 1)
    e.call('ScanRXFast', (8,), [('idle', 10**6)], tmo=600, quiet=True)
    e.call('FStart', quiet=True); f0 = e.u.reg_read(A.UC_ARM_REG_R0)
    e.call('DeltaF', quiet=True); df = e.u.reg_read(A.UC_ARM_REG_R0)
    w = 0
    for k in range(8, 392):                       # away from the first and last segment
        v = struct.unpack('<ff', bytes(e.u.mem_read(e.sym['values'] + 8 * k, 8)))
        zt = zres(f0 + k * df); w = max(w, abs(complex(*v) - zt) / abs(zt))
    return w
cfg('CUBIC', 1); fc = fast_err(); cfg('CUBIC', 0); fp = fast_err(); cfg('CUBIC', 1)
check('FAST: cubic closer to the true curve', fc < fp, 'cubic %.3f%%  parabola %.3f%%' % (fc * 100, fp * 100))
# 4) Smoothing on G, SWR minimum (auto cursor) from the measured data
def setv(k, z): e.u.mem_write(e.sym['values'] + 8 * k, struct.pack('<ff', z.real, z.imag))
def getv(sym, k): return complex(*struct.unpack('<ff', bytes(e.u.mem_read(e.sym[sym] + 8 * k, 8))))
for k in range(401):
    setv(k, complex(150, 0))                      # SWR 3
for k in range(250, 271):
    setv(k, complex(75, 0))                       # broad SWR 1.5
setv(100, complex(55, 0))                         # one point SWR 1.1 (lost by smoothing)
setv(300, complex(1000, 0)); setv(301, complex(25, 0)); setv(302, complex(1000, 0))
e.w32(e.sym['drawEnd'], 400); e.w32(e.sym['isMeasured'], 1); e.w32(e.sym['scanning'], 0)
e.w32(e.sym['AutoCursor'], 2); e.w32(e.sym['f1'], 13000000)
e.call('DrawVSWR', quiet=True)
check('SWR minimum from measured data', e.r32(e.sym['cursorPos']) == 100, 'cursor %d' % e.r32(e.sym['cursorPos']))
G = lambda z: (z - 50) / (z + 50); Z = lambda g: 50 * (1 + g) / (1 - g)
want = Z((G(1000) + G(25) + G(1000)) / 3)
got = getv('smoothVals', 301)
check('smoothing averages G (not Z)', abs(got - want) / abs(want) < 1e-3, '%s vs %s (Z avg %.0f)' % (got, want, (1000 + 25 + 1000) / 3))

# 5) S11 graph: a held scale (continuous scan) from other data must not cut a deeper dip
e.h['RedrawWindow'] = lambda q: 'real'          # stubbed in 3)
rd = lambda sym: struct.unpack('<f', bytes(e.u.mem_read(e.sym[sym], 4)))[0]
wf = lambda sym, v: e.u.mem_write(e.sym[sym], struct.pack('<f', v))
for k in range(401):
    setv(k, complex(150, 0))
setv(200, complex(50.4, 0))                       # S11 about -48 dB
e.w32(e.sym['holdScale'], 1); wf('MIN_S11', -1.05); e.u.mem_write(e.sym['grType'], bytes([4]))  # GRAPH_S11
e.call('RedrawWindow', quiet=True)
check('held S11 scale grows to the dip', rd('MIN_S11') < -45, '%.1f dB' % rd('MIN_S11'))
setv(200, complex(150, 0)); wf('MIN_S11', -60.0)
e.call('RedrawWindow', quiet=True)
check('held S11 scale kept when data is above', abs(rd('MIN_S11') + 60) < 0.01, '%.1f dB' % rd('MIN_S11'))
e.w32(e.sym['holdScale'], 0); e.u.mem_write(e.sym['grType'], bytes([0]))

print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
