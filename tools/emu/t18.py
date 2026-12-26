from emu import *
e=Emu(); e.init(0)
import os; T=os.path.dirname(os.path.abspath(__file__))
P=48
e.stub('UB_ADC3_SINGLE_Read_MW',lambda q:2450)
e.call('CFG_SetParam',(P,4150),[],tmo=5,quiet=1)
def get():
    e.call('CFG_GetParam',(P,),[],tmo=5,quiet=1); return e.r(0)
print('start cfg',hex(get()))
e.call('MenuSettings',(),[('idle',5),('tap',240,158),('idle',300),('shot','shown'),('tap',357,233),('idle',20),('shot','after Hide'),('tap',30,22),('idle',5),('tap',30,22),('idle',5)],tmo=300)
print('after hide cfg',hex(get()),'hidden',e.var('bat_hidden'),'Vmax',e.var('Volt_max_Display'))
e.call('MenuSettings',(),[('idle',5),('tap',240,158),('idle',20),('shot','reopened'),('tap',357,233),('idle',20),('shot','after Show'),('tap',30,22),('idle',5),('tap',30,22),('idle',5)],tmo=300)
print('after show cfg',hex(get()),'hidden',e.var('bat_hidden'))
e.call('CFG_SetParam',(P,0),[],tmo=5,quiet=1); e.call('InitVoltage',(),[],tmo=20,quiet=1)
print('old 0 ->hidden',e.var('bat_hidden'),'Vmax',e.var('Volt_max_Display'))
e.sheet(T+'/o/bat.png',2)
