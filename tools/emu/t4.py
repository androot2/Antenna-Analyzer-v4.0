from emu import *
from t2 import common,I,S
w=sys.argv[1]; day=int(sys.argv[2]); e=Emu(); e.init(day); common(e)
for n in ('f_open','f_stat','f_mkdir','f_opendir'): e.stub(n,0)
def fw(q): q.w32(q.r(3),q.r(2)); return 0
e.stub('f_write',fw)
if w=='snap':
    e.call('Single_Frequency_Proc',(),[('idle',200)]+[('tap',225,255)]+[('idle',6),('tap',450,22),('idle',300)]+S('single snap'),tmo=280)
    e.call('TDR_Proc',(),I+[('tap',320,255)]+I+[('tap',230,255)]+[('idle',6),('tap',450,22),('idle',30)]+S('tdr snap'),tmo=280)
if w=='spec':
    e.call('SPECTR_FindFreq',(),I+[('tap',415,252)]+[('idle',30)]+S('spectrum')+[('tap',60,180)]+[('idle',30)]+S('oneband'),tmo=280)
    e.call('WeakSignal_Proc',(),[('idle',20),('tap',330,250)]+[('idle',60)]+S('send')+[('tap',330,250)]+[('idle',30)]+S('after'),tmo=280)
e.sheet(T+'/o/%s%d.png'%(w,day),2)
