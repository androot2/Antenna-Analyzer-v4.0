# Si5351 driver: after a frequency change it waits for the lock of the PLL it reset
# (status reg 0, LOL bits), at most SI5351_LOCK_TMO_MS, and counts the timeouts.
# The real driver runs; the I2C bus (CAMERA_IO_*) is a model of the chip.
from emu import *
e = Emu(); e.init(0)
for n in list(e.h):
    if n.startswith(('si5351', 'SI5351')):
        e.h[n] = lambda q: 'real'
chip = {'reads': 0, 'lockA': 0, 'lockB': 0, 'resets': []}   # lockX: status reads until locked, -1 never
def wr(q):
    if q.r(1) == 177:
        v = q.r(2); chip['resets'].append(v)
        if v & 0x20: chip['cntA'] = chip['lockA']
        if v & 0x80: chip['cntB'] = chip['lockB']
    return 0
def rd(q):
    if q.r(1) != 0:
        return 0
    chip['reads'] += 1; st = 0
    for k, bit in (('A', 0x20), ('B', 0x40)):
        c = chip.get('cnt' + k, 0)
        if c != 0:
            st |= bit
            if c > 0: chip['cnt' + k] = c - 1
    return st
e.stub('CAMERA_IO_Write', wr); e.stub('CAMERA_IO_WriteBulk', 0); e.stub('CAMERA_IO_Read', rd)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-46s %-26s %s' % (name, info, 'OK' if good else 'FAIL'))
tmo = lambda: e.r32(e.sym['si5351_lockTimeouts'])
def setf(fn, f, la, lb):
    chip.update(reads=0, lockA=la, lockB=lb, resets=[]); t0 = e.tick; n0 = tmo()
    e.call(fn, (f,), quiet=True)
    return chip['reads'], tmo() - n0, e.tick - t0

r, t, dt = setf('si5351_SetF0', 14000000, 3, 0)
check('CLK0: PLL A reset, waits 3 reads for lock', chip['resets'] == [0x20] and r == 4 and t == 0, 'reads %d' % r)
r, t, dt = setf('si5351_SetF0', 280000000, -1, 0)
check('CLK0 no lock: gives up, timeout counted', t == 1 and 9 <= dt <= 40, 'reads %d, %d ticks' % (r, dt))
r, t, dt = setf('si5351_SetLO', 14000000, -1, 2)
check('CLK1: waits for PLL B only (A unlocked)', chip['resets'] == [0x80] and r == 3 and t == 0, 'reads %d' % r)
r, t, dt = setf('si5351_SetF0', 14000000, 0, 0)
check('locked at once: one status read', r == 1 and t == 0, 'reads %d' % r)
# 7th harmonic (Config "7th harmonic"): GEN_Harmonic and the frequency sent to the Si5351
import re, os
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
for n in ('GEN_Harmonic', 'GEN_SetMeasurementFreq', 'GEN_Init'):
    e.h[n] = lambda q: 'real'
e.stub('si5351_Init', 0)
e.call('GEN_Init', quiet=True)                 # driver pointers
f0 = []
e.stub('si5351_SetF0', lambda q: f0.append(q.r(0)) or 0); e.stub('si5351_SetLO', 0); e.stub('DSP_GetIF', 10031)
cfg('SI5351_MAX_FREQ', 200000000)
def harm(f):
    e.call('GEN_Harmonic', (f,), quiet=True); return e.u.reg_read(UC_ARM_REG_R0)
cfg('HARM7', 0)
off = [harm(f) for f in (200000000, 200000001, 600000000, 600000001, 1000000001, 1400000000)]
cfg('HARM7', 1)
on = [harm(f) for f in (200000000, 200000001, 600000000, 600000001, 1000000001, 1400000000)]
check('harmonics Off: 1 3 3 5 5 5', off == [1, 3, 3, 5, 5, 5], str(off))
check('harmonics On:  1 3 3 5 7 7', on == [1, 3, 3, 5, 7, 7], str(on))
e.call('GEN_SetMeasurementFreq', (1400000000,), quiet=True)
check('1400 MHz with 7th: Si5351 at 200 MHz', f0 and f0[-1] == 200000000, str(f0[-1:]))

print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
