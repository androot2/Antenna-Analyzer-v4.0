# Sweep screen look: top bar, grid, dashed cursor with diamond, right column, footer icons
from emu import *
import sys
DAY='day' in sys.argv
e=Emu(); e.init(1 if DAY else 0)
import os; T=os.path.dirname(os.path.abspath(__file__))
F=[0]
def meas(q):
    F[0]=q.r(0); q.tick+=5; return 0
def z(q):
    f=F[0]/1e6; d=(f-14.1)/0.15
    return complex(50+30*d*d/(1+d*d), 60*d/(1+0.3*d*d))
e.stub('DSP_Measure',meas)
for P,v in ((1,13000000),(2,13),(20,0)): e.call('CFG_SetParam',(P,v),[],tmo=5,quiet=1)
e.stub('DSP_MeasuredZ',z)
e.stub('GEN_SetMeasurementFreq',0)
# battery shown in the top bar (icon only, no voltage)
e.var('Volt_max_Display',4200,'<i'); e.var('VoltFloat',3.9,'<f'); e.var('percent',70.0,'<f')
sc=[('idle',5),('idle',400),('shot','VSWR, FAST'),
    ('tap',466,184),('idle',5),('tap',466,184),('idle',10),('shot','> x2'),
    ('tap',200,255),('idle',30),('shot','LOG2'),
    ('tap',278,255),('idle',30),('shot','TYPE 1'),
    ('tap',278,255),('idle',30),('shot','TYPE 2'),
    ('tap',278,255),('idle',30),('shot','TYPE 3'),
    ('tap',278,255),('idle',30),('shot','TYPE 4'),
    ('tap',278,255),('idle',30),('shot','TYPE 5'),
    ('tap',120,255),('idle',20),('shot','MENU 2'),
    ('tap',25,255),('idle',10)]
e.call('PANVSWR2_Proc',(),sc,tmo=3000)
print('err',e.err)
e.sheet(T+('/o/t65d.png' if DAY else '/o/t65.png'),2)
