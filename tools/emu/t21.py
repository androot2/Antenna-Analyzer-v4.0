from emu import *
import math, sys
e=Emu(); e.init(0)
import os; T=os.path.dirname(os.path.abspath(__file__))
F=[0]; SH=[0.0]
def meas(q):
    F[0]=q.r(0); q.tick+=5; return 0
def z(q):
    f=F[0]/1e6; d=(f-14.1-SH[0])/0.15
    return complex(50+30*d*d/(1+d*d)*1.0, 60*d/(1+0.3*d*d))
e.stub('DSP_Measure',meas)
for P,v in ((1,13000000),(2,13),(20,0)): e.call('CFG_SetParam',(P,v),[],tmo=5,quiet=1); e.stub('DSP_MeasuredZ',z)
for n in ('GEN_SetMeasurementFreq',): e.stub(n,0)
sc=[('idle',5),('tap',10,70),('idle',3),('shot','first scan, part'),('idle',300),('shot','first scan done'),
    ('tap',440,258),('idle',12),('shot','Scan: live update'),('idle',600),('shot','Scan done'),
    ('tap',466,184),('idle',5),('tap',466,184),('idle',5),('tap',466,184),('idle',10),('shot','> x3'),
    ('tap',466,132),('idle',10),('shot','< x1'),
    ('tap',368,258),('idle',30),('shot','Auto on'),('tap',368,258),('idle',40),('shot','Auto off'),
    ('tap',120,258),('idle',10),('shot','Store'),('tap',120,258),('idle',10),('shot','Load'),
    ('tap',25,258),('idle',10)]
def shift(q):
    return 0
e.call('PANVSWR2_Proc',(),sc,tmo=3000)
print('err',e.err)
e.sheet(T+'/o/sweep2.png',2)
