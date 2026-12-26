from emu import *
import sys
e=Emu(); e.init(0)
import os; T=os.path.dirname(os.path.abspath(__file__))
RAW=int(sys.argv[2])
e.stub('UB_ADC3_SINGLE_Read_MW',lambda q:RAW)
for n in ('PROTOCOL_Reset','PROTOCOL_Handler','getTime','getDate'): e.stub(n,0)
def initv(q):
    q.var('Volt_max_Display',4200); q.var('Volt_min_Display',3300); q.var('Volt_max_Factor',614)
    q.var('CountMax',100); q.var('cntr',0); q.var('BattVoltage',0); return 0
e.stub('InitVoltage',initv)
e.call('MainWnd',(),[('idle',400),('shot','main')],tmo=200)
e.sheet(T+'/o/'+sys.argv[1],1)
