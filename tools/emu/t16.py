from emu import *
import sys
e=Emu(); e.init(0)
import os; T=os.path.dirname(os.path.abspath(__file__))
e.stub('UB_ADC3_SINGLE_Read_MW',lambda q:2400)
for n in ('PROTOCOL_Reset','PROTOCOL_Handler','getTime','getDate'): e.stub(n,0)
def cfg(q):
    return 'real'
e.call('MainWnd',(),[('idle',400),('shot','main')],tmo=200)
e.sheet(T+'/o/'+(sys.argv[1] if len(sys.argv)>1 else 'main.png'),1)
