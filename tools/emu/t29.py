from emu import *
from t2 import common,I,S
e=Emu(); e.init(0); common(e); e.stub('SSTV_Decode',0,True)
X=lambda n,sc,tmo=150: (lambda: e.call(n,(),sc,tmo=tmo))
jobs=[('MultiSWR_Proc',[('idle',40)]+S('multi')),('Quartz_proc',I+S('quartz')),('SPECTR_FindFreq',I+S('find')),
 ('Single_Frequency_Proc',[('idle',200)]+S('single')),('Tune_SWR_Proc',[('idle',40)]+S('tune')),('TDR_Proc',I+S('tdr')),
 ('GENERATOR_Window_Proc',[('idle',60)]+S('gen')),('Measure_LCR_Proc',[('idle',40)]+S('lc')),('WeakSignal_Proc',[('idle',20)]+S('wspr')),
 ('SSTV_Proc',I+S('sstv')),('Reload_Proc',I+S('reload'))]
for n,sc in jobs:
    try: e.call(n,(),sc,tmo=200)
    except Exception as x: print(n,'ERR',x)
e.stub('OSL_IsTXCorrLoaded',1); e.stub('OSL_CorrectTX',lambda q:'real')
try: e.call('Track_Proc',(),I+S('s21'),tmo=200)
except Exception as x: print('track',x)
e.sheet(T+'/o/caps2.png',3)
