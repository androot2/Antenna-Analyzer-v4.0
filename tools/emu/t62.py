# Sweep, OSL / HW calibration: blocks per point by the Si5351 harmonic (GEN_Scans). "Sweep N scans" = N on the 7th harmonic,
# N-2 on the 5th, N-4 on the 3rd, N-6 on the fundamental, at least 1.
import os, re
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
e = Emu(); e.init(0)
for n in ('GEN_Harmonic', 'GEN_Scans'):
    e.h[n] = lambda q: 'real'
calls = []
e.stub('DSP_Measure', lambda q: calls.append((q.r(0), q.r(3))) or 0)
e.stub('DSP_MeasuredZ', lambda q: complex(50, 0))
e.stub('RedrawWindow', 0)
cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
cfg('SI5351_MAX_FREQ', 270000000); cfg('HARM7', 1); cfg('BAND_FMAX', 2000000000); cfg('PAN_CENTER_F', 0)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-44s %-30s %s' % (name, info, 'OK' if good else 'FAIL'))
BS1000M = 19                                       # BSVALUES index of 1 GHz
def sweep(f1, n):
    cfg('PAN_NSCANS', n); calls.clear()
    e.w32(e.sym['f1'], f1); e.u.mem_write(e.sym['span'], bytes([BS1000M]))
    e.w32(e.sym['isMeasured'], 0); e.w32(e.sym['genRunning'], 1)
    e.call('ScanRXFast', (1,), [('idle', 10**6)], tmo=600, quiet=True)
    return {}.__class__((f, k) for f, k in calls)
def want(f, n):
    h = 1 if f <= 270e6 else 3 if f <= 810e6 else 5 if f <= 1350e6 else 7
    return max(1, n - (7 - h))
for f1, n in ((100000000, 7), (900000000, 7), (100000000, 15), (900000000, 1)):
    got = sweep(f1, n)
    bad = [(f, k, want(f, n)) for f, k in got.items() if k != want(f, n)]
    check('N=%d, %d-%d MHz: blocks by harmonic' % (n, f1 // 1000000, f1 // 1000000 + 1000), not bad and got,
          'per harmonic: %s' % sorted(set(got.values())))
# OSL (Short) and HW calibration: "OSL N scans" by the same rule
cfg('OSL_NSCANS', 7); cfg('OSL_SELECTED', 0); cfg('BAND_FMAX', 1300000000)
e.stub('f_open', 4)
for name in ('OSL_ScanShort', 'OSL_ScanErrCorr'):
    calls.clear()
    e.call(name, (0,), tmo=900, quiet=True)
    got = dict((f, k) for f, k in calls)
    bad = [(f, k, want(f, 7)) for f, k in got.items() if k != want(f, 7)]
    check('%s, N=7: blocks by harmonic' % name, not bad and got, 'per harmonic: %s' % sorted(set(got.values())))
# Measurements ("Meas. N scans"): single freq at 1000 MHz (5th harmonic) and its graph points
cfg('MEAS_NSCANS', 7); cfg('MEAS_F', 1000000000); calls.clear()
e.call('Single_Frequency_Proc', (), [('idle', 200)], tmo=300, quiet=True)
nsc = [(f, k) for f, k in calls if k != 1]       # without the quick first look (always 1 block, not "Meas. N scans")
check('single freq 1000 MHz, N=7: 5 blocks', nsc and all(k == want(f, 7) for f, k in nsc) and (1000000000, 5) in nsc,
      str(sorted(set(nsc))[:3]))
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
