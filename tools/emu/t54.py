# Oscillator Test: 3 equal passes, a line per pass; Save with new limits warns and
# restarts; CANCEL works during the test. Model: signal only up to 240 MHz.
import os, re
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
T = os.path.dirname(os.path.abspath(__file__))

e = Emu(); e.init(0); e.shots = []
cfg = lambda n, v=None: (v is not None and e.call('CFG_SetParam', (P(n), v), quiet=True), e.r32(e.sym['g_cfg_array'] + 4 * P(n)))[1]
st = {'f': 0, 'polls': 0, 'sets': 0}
def set_f(q): st['f'] = q.r(0); st['polls'] = 0; st['sets'] += 1; return 0
def locked():
    f, mx = st['f'], cfg('SI5351_MAX_FREQ')
    h = 1 if f <= mx else 3 if f <= 3 * mx else 5 if (f <= 5 * mx or not cfg('HARM7')) else 7   # as GEN_Harmonic
    eff = f / h
    return eff <= 240e6
e.stub('GEN_SetMeasurementFreq', set_f)
e.stub('DSP_Measure2', 0)
e.stub('DSP_MeasuredMagVmv', lambda q: 1.0 if locked() else 0.0)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-46s %-24s %s' % (name, info, 'OK' if good else 'FAIL'))

warns = []
def warning(q):                                # the restart follows it: stop the run here
    warns.append(q.cstr(q.r(0))); raise Done()
e.stub('WARNING', warning)
# 1. full test, Save with new limits: warning "Calibrate again", then restart
cfg('SI5351_MAX_FREQ', 160000000); cfg('BAND_FMAX', 600000000)
e.call('OsciTest', (), [('idle', 3000), ('shot', 'result, new limits'), ('tap', 450, 22), ('idle', 5)], tmo=1800)
check('saved Si5351 max (240 MHz -> 200)', cfg('SI5351_MAX_FREQ') == 200000000, str(cfg('SI5351_MAX_FREQ')))
check('saved band max', cfg('BAND_FMAX') == 1000000000, str(cfg('BAND_FMAX')))
check('new limits: "Calibrate again" before restart', warns == ['Calibrate again'], str(warns))
# 1b. same limits as now: Save without warning, back to the menu
warns.clear()
e.call('OsciTest', (), [('idle', 3000), ('shot', 'result, same limits'), ('tap', 450, 22), ('idle', 5)], tmo=1800)
check('same limits: no warning', not warns, str(warns))
# 1c. "7th harmonic" On: harmonic passes 6.5 .. 7 x fmax, band limit 7 x 200 MHz
warns.clear(); cfg('HARM7', 1); cfg('SI5351_MAX_FREQ', 160000000)
e.call('OsciTest', (), [('idle', 3000), ('shot', '7th harmonic'), ('tap', 450, 22), ('idle', 5)], tmo=1800)
check('7th: saved Si5351 max', cfg('SI5351_MAX_FREQ') == 200000000, str(cfg('SI5351_MAX_FREQ')))
check('7th: saved band max 7 x 200 MHz', cfg('BAND_FMAX') == 1400000000, str(cfg('BAND_FMAX')))
cfg('HARM7', 0)
# 2. CANCEL during the 1st pass: returns at once, old value kept
cfg('SI5351_MAX_FREQ', 160000000)
st['sets'] = 0                                 # (emulator ticks are not real time: count points)
e.call('OsciTest', (), [('idle', 15), ('shot', 'before cancel'), ('tap', 30, 22), ('idle', 30)], tmo=600)
check('CANCEL: old Si5351 max kept', cfg('SI5351_MAX_FREQ') == 160000000, str(cfg('SI5351_MAX_FREQ')))
check('CANCEL: stops at the next point', st['sets'] <= 17, '%d points (15 before the tap)' % st['sets'])
e.sheet(os.path.join(T, 'o', 't54.png'), 1)
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
