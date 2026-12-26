# Quartz window: CAL (fixture C0, no quartz), MEASURE (wide + fine scan), results, GRAPH, and
# EXIT during a scan. Model: 10 MHz quartz Lm 10 mH, Rm 10 Ohm, C0 4 pF, fixture 3 pF.
import os, re, math, cmath
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
T = os.path.dirname(os.path.abspath(__file__))
e = Emu(); e.init(0); e.shots = []
e.call('CFG_SetParam', (P('MEAS_F'), 10000000), quiet=True)
e.call('CFG_SetParam', (P('PAN_NSCANS'), 1), quiet=True)
LM, RM, C0, CF = 10e-3, 10.0, 4e-12, 3e-12
FS = 10e6
CM = 1 / ((2 * math.pi * FS) ** 2 * LM)
st = {'f': 1e6, 'quartz': False, 'n': 0}
def zmodel(f):
    w = 2 * math.pi * f
    y = 1j * w * CF
    if st['quartz']:
        y += 1j * w * C0 + 1 / complex(RM, w * LM - 1 / (w * CM))
    return 1 / y
def meas(q): st['f'] = q.r(0); st['n'] += 1; return 0
e.stub('DSP_Measure', meas)
e.stub('DSP_MeasuredZ', lambda q: complex(zmodel(st['f'])))
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-40s %-36s %s' % (name, info, 'OK' if good else 'FAIL'))
f32 = lambda sym: struct.unpack('<f', bytes(e.u.mem_read(e.sym[sym], 4)))[0]
import struct
ACT = (440, 22); GRAPH = (330, 74); EXIT = (40, 22)
e.call('Quartz_proc', (), [('idle', 5), ('shot', 'start'), ('tap', *ACT), ('idle', 400), ('shot', 'after CAL'),
                           ('do', lambda q: st.update(quartz=True)), ('tap', *ACT), ('idle', 1500), ('shot', 'results'),
                           ('tap', *GRAPH), ('idle', 30), ('shot', 'graph'), ('tap', 240, 150), ('idle', 30),
                           ('tap', *EXIT), ('idle', 10)], tmo=1500, quiet=True)
fs, fp = e.r32(e.sym['Fs']), e.r32(e.sym['Fp'])
fp_true = FS * math.sqrt(1 + CM / (C0 + CF))
check('C0 of the fixture', abs(f32('s_quCfix') - CF) < 0.3e-12, '%.2f pF' % (f32('s_quCfix') * 1e12))
check('Fs', abs(fs - FS) <= 50, '%d Hz' % fs)
check('Fp', abs(fp - fp_true) <= 100, '%d Hz (true %.0f)' % (fp, fp_true))
check('Rs', abs(f32('Rs') - RM) < 1.5, '%.2f Ohm' % f32('Rs'))
check('quartz C0', abs(f32('s_quC0') - C0) < 0.5e-12, '%.2f pF' % (f32('s_quC0') * 1e12))
check('Ls', abs(f32('s_quLs') - LM) / LM < 0.1, '%.2f mH' % (f32('s_quLs') * 1e3))
# EXIT during the wide scan: back after a few points
st['n'] = 0
e.call('Quartz_proc', (), [('idle', 5), ('tap', *ACT), ('idle', 300), ('tap', *ACT), ('idle', 8), ('tap', *EXIT), ('idle', 50)], tmo=600, quiet=True)
check('EXIT stops the scan', 0 < st['n'] < 300, '%d points measured' % st['n'])
e.sheet(os.path.join(T, 'o', 't59.png'), 2)
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
