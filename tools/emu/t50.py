# TUNE SWR bar: SWR sweeps 1 -> 6 -> 1.2; shots of the shaded bar, its glide
# (columns per reading) and the 180 degree orientation.
import os, sys
from emu import *
T = os.path.dirname(os.path.abspath(__file__))
rot = int(sys.argv[1]) if len(sys.argv) > 1 else 0
e = Emu(); e.init(0)
if rot:
    e.call('LCD_Set_Orientation', (1,), quiet=True)
N = [0]
def swr_now():
    n = N[0]
    if n < 60: return 1.05
    if n < 140: return 1.05 + (n - 60) * 0.06   # up to ~5.9
    if n < 200: return 5.9
    return 1.2
def meas(q):
    N[0] += 1; q.tick += 18; return 0
def z(q):
    s = swr_now(); return complex(50.0 * s, 0.0)   # resistive load, SWR = R / 50
e.stub('DSP_Measure', meas); e.stub('DSP_MeasuredZ', z)
for n in ('GEN_SetMeasurementFreq', 'SND_Tone', 'SND_ToneOff'): e.stub(n, 0)
seq = [('idle', 55), ('shot', 'SWR 1.05'), ('idle', 40), ('shot', 'rising, SWR ~3.3'),
       ('idle', 45), ('shot', 'rising ~5.9'), ('idle', 50), ('shot', 'SWR 5.9 steady'),
       ('idle', 6), ('shot', 'falling to 1.2 (glide)'), ('idle', 40), ('shot', 'SWR 1.2'),
       ('tap', 40, 250), ('idle', 5)]
e.call('Tune_SWR_Proc', (), seq, tmo=3000)
print('readings', N[0], 'err', e.err)
e.sheet(T + '/o/t50_%d.png' % rot, 3)
