from emu import *
e=Emu(); e.init(0)
for n in ('PROTOCOL_Reset','PROTOCOL_Handler','getTime','getDate'): e.stub(n,0)
e.var('s_page',2)   # the tile is on the right page
e.call('MainWnd',(),[('idle',200),('shot','main'),('tap',332,227),('idle',200),('shot','after FLIP'),
    ('tap',148,45),('idle',200),('shot','after FLIP again'),('tap',425,227),('idle',60),('shot','settings')],tmo=400)
e.sheet(T+'/o/t34.png',2)
