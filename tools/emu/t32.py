from emu import *
e=Emu(); e.init(0)
e.call('CFG_ParamWnd',(),[('idle',20),('shot','groups'),('tap',400,85),('idle',20),('shot','comm'),('tap',240,80),('idle',20),('shot','tap item')],tmo=200)
e.sheet(T+'/o/t32.png',2)
