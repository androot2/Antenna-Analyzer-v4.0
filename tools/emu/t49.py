# Sweep span: about f/3 when not set, remembered by the sweep, not changed by the
# frequency entry of other windows; auto span in the sweep's FREQ window.
import os, struct
from emu import *
T = os.path.dirname(os.path.abspath(__file__))
PAN_F1, PAN_SPAN = 1, 2          # CFG_PARAM_* indices (config.h)
BS = [2, 4, 10, 20, 40, 100, 200, 400, 1000, 2000, 4000, 10000, 20000, 40000,
      100000, 200000, 400000, 500000, 700000, 1000000]   # BSVALUES, kHz
e = Emu(); e.init(0)
e.stub('DSP_Measure', lambda q: 0); e.stub('GEN_SetMeasurementFreq', 0)
ok = []

def cfg(p, v=None):
    if v is not None:
        e.call('CFG_SetParam', (p, v), quiet=True)
    e.call('CFG_GetParam', (p,), quiet=True)
    return e.u.reg_read(UC_ARM_REG_R0)

def check(name, got, want):
    ok.append(got == want)
    print('%-40s got %-10s want %-10s %s' % (name, got, want, 'OK' if got == want else 'FAIL'))

EXIT = [('idle', 5), ('shot', 'sweep'), ('tap', 25, 258), ('idle', 20)]
# 1. old index in the config -> about f/3 (14 MHz -> 4 MHz), stored in kHz on exit
cfg(PAN_F1, 14000000); cfg(PAN_SPAN, 3)
e.call('PANVSWR2_Proc', (), EXIT, tmo=3000)
check('old index -> f/3 (14 MHz)', cfg(PAN_SPAN), 4000)
# 2. a span set in the sweep is kept
cfg(PAN_SPAN, 10000)
e.call('PANVSWR2_Proc', (), EXIT, tmo=3000)
check('remembered span', cfg(PAN_SPAN), 10000)
# 3. frequency entry like SINGLE FREQ (autoSpan off) leaves the sweep settings alone
A = 0x2004F800
NUM = lambda i: (10 + (i % 3) * 56 + 26, 52 + (i // 3) * 44 + 20)   # keypad keys
OK = (460, 22)
e.u.mem_write(A, struct.pack('<II', 7000, 0))
e.call('PanFreqWindow', (A, A + 4, 0), [('idle', 3), ('tap',) + NUM(9), ('tap',) + NUM(0), ('tap',) + OK, ('idle', 5)], tmo=200)
check('entry (single) changed f', e.r32(A), 17000)
check('entry (single): PAN_F1 untouched', cfg(PAN_F1), 14000000)
check('entry (single): PAN_SPAN untouched', cfg(PAN_SPAN), 10000)
# 4. sweep FREQ window (autoSpan on): 14000 -> 4000 kHz gives 1 MHz
e.u.mem_write(A, struct.pack('<II', 14000, 10))
e.call('PanFreqWindow', (A, A + 4, 1), [('idle', 3), ('tap',) + NUM(9), ('tap',) + NUM(10), ('idle', 3), ('shot', 'auto 4 MHz'), ('tap',) + OK, ('idle', 5)], tmo=200)
check('auto span 4000 kHz', BS[e.r32(A + 4)], 1000)
# 5. after >> the span stays when the frequency changes
e.u.mem_write(A, struct.pack('<II', 14000, 10))
e.call('PanFreqWindow', (A, A + 4, 1), [('idle', 3), ('tap', 443, 72), ('tap',) + NUM(9), ('tap',) + NUM(10), ('tap',) + OK, ('idle', 5)], tmo=200)
check('>> (10 -> 20 MHz) then digit: kept', BS[e.r32(A + 4)], 20000)
# 6. band key 40 m: span covers the band
e.u.mem_write(A, struct.pack('<II', 14000, 10))
e.call('PanFreqWindow', (A, A + 4, 1), [('idle', 3), ('tap', 447, 116), ('idle', 3), ('shot', 'band 40'), ('tap',) + OK, ('idle', 5)], tmo=200)
check('band 40: f', e.r32(A), 7000)
check('band 40: span >= band', BS[e.r32(A + 4)] in (200, 400), True)
# 6b. no span (pBs NULL): the band keys fill its place (40 m where >> was), the frequency comes back, 0 stays untouched
e.u.mem_write(A, struct.pack('<II', 14000, 0x5A5A)); e.u.mem_write(0, b'\x77' * 4)
e.call('PanFreqWindow', (A, 0, 0), [('idle', 3), ('shot', 'no span'), ('tap', 447, 72), ('idle', 3), ('tap',) + OK, ('idle', 5)], tmo=200)
check('no span: band 40', e.r32(A), 7000)
check('no span: nothing written to NULL', e.r32(0), 0x77777777)
e.call('PanFreqWindow', (A, 0, 0), [('idle', 3), ('tap',) + OK, ('idle', 5)], tmo=200)
check('no span: OK without a change', e.u.reg_read(UC_ARM_REG_R0) & 255, 0)
# 7. SpanNear / SpanCover
for k, want in ((600, 400), (1167, 1000), (2333, 2000), (4667, 4000), (48000, 40000), (1, 2), (5000000, 1000000)):
    e.call('SpanNear', (k,), quiet=True); check('SpanNear(%d)' % k, BS[e.u.reg_read(UC_ARM_REG_R0)], want)
for k, want in ((200, 200), (300, 400), (3000, 4000), (2000000, 1000000)):
    e.call('SpanCover', (k,), quiet=True); check('SpanCover(%d)' % k, BS[e.u.reg_read(UC_ARM_REG_R0)], want)
e.sheet(T + '/o/t49.png', 3)
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
