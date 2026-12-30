# Signal Level screen: peak I / V at the codec input vs frequency (dbg_min / dbg_max
# after each DSP_Measure), previous scan dimmed, STOP during the scan; calibration menu.
import os, re, struct, math
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
T = os.path.dirname(os.path.abspath(__file__))
e = Emu(); e.init(0); e.shots = []
cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
cfg('BAND_FMIN', 100000); cfg('BAND_FMAX', 1300000000); cfg('SI5351_MAX_FREQ', 270000000); cfg('SYNTH_TYPE', 0)
st = {'gain': 1.0, 'n': 0}
def level(f):                                   # model: falls with f, -10 dB at 810 MHz, V clips below 1 MHz
    db = -6 - 20 * f / 1.3e9 - (10 if f > 810e6 else 0)
    return db, (0.5 if f < 1e6 else db + 3)
def meas(q):
    f = q.r(0); st['n'] += 1
    i, v = level(f)
    for ch, db in ((0, i), (1, v)):
        p = min(32767, int(32768 * 10 ** (db / 20) * st['gain']))
        e.u.mem_write(e.sym['dbg_min'] + 2 * ch, struct.pack('<h', -p))
        e.u.mem_write(e.sym['dbg_max'] + 2 * ch, struct.pack('<h', p))
    return 0
e.stub('DSP_Measure', meas)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-46s %-30s %s' % (name, info, 'OK' if good else 'FAIL'))
lv = lambda scan, ch, i: struct.unpack('<h', bytes(e.u.mem_read(e.sym['s_lv'] + 2 * ((scan * 2 + ch) * 216 + i), 2)))[0]
n = lambda scan: e.r32(e.sym['s_n'] + 4 * scan)

e.call('SigLevel_Proc', (), [('idle', 5), ('shot', 'start'), ('tap', 450, 22), ('idle', 400), ('shot', 'scan 1'),
                            ('do', lambda q: st.update(gain=0.5)), ('tap', 450, 22), ('idle', 400), ('shot', 'scan 2: -6 dB, previous dim'),
                            ('tap', 30, 22), ('idle', 5)], tmo=900)
check('full scan: 216 points', n(0) == 216 and n(1) == 216, '%d / %d' % (n(0), n(1)))
check('V clipped at 100 kHz (scan 1: 0 dBFS)', lv(1, 1, 0) >= -3, str(lv(1, 1, 0)))
i810 = next(i for i in range(216) if 100000 + (1300000000 - 100000) * i // 215 > 810e6)
check('step -10 dB at 810 MHz seen', lv(1, 0, i810 - 1) - lv(1, 0, i810) > 90, '%d -> %d' % (lv(1, 0, i810 - 1), lv(1, 0, i810)))
check('scan 2 is 6 dB lower than scan 1', abs((lv(1, 0, 100) - lv(0, 0, 100)) - 60) <= 2, '%d vs %d' % (lv(1, 0, 100), lv(0, 0, 100)))
# STOP during the scan
st['n'] = 0
e.call('SigLevel_Proc', (), [('idle', 5), ('tap', 450, 22), ('idle', 20), ('tap', 450, 22), ('idle', 20), ('shot', 'stopped'),
                            ('tap', 30, 22), ('idle', 5)], tmo=600)
check('STOP: scan ends early', 0 < n(0) < 216, '%d points' % n(0))
# calibration menu with 5 tiles
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
st['n'] = 0
e.var('s_page', 2)   # CONFIG is on the right page
e.call('MainWnd', (), [('idle', 150), ('tap', 425, 225), ('idle', 150), ('tap', 400, 80), ('idle', 150), ('shot', 'calibration menu'),
                       ('tap', 240, 248), ('idle', 150), ('shot', 'tile 5 opens Signal Level')], tmo=240, quiet=True)
check('5th tile opens Signal Level', st['n'] == 0 and len(e.shots) == 6, 'shots %d' % len(e.shots))
e.sheet(os.path.join(T, 'o', 't56.png'), 2)
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
