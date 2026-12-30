from emu import *
e=Emu(); e.init(0)
for n in ('PROTOCOL_Reset','PROTOCOL_Handler','getTime','getDate'): e.stub(n,0)
e.var('s_page',2)   # the tile is on the right page
e.call('MainWnd',(),[('idle',200),('shot','main'),('tap',239,227),('idle',40),('shot','cube'),('tap',50,25),('idle',100),('shot','back')],tmo=600)
e.sheet(T+'/o/t36.png',2)
