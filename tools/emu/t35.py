from emu import *
e=Emu(); e.init(0)
sc=[('idle',2),('shot','frame 3'),('idle',25),('shot','frame 30'),('idle',40),('shot','frame 70'),
    ('tap',240,140,1),('tap',300,150,1),('tap',360,160,1),('tap',420,170,1),('idle',3),('shot','after drag'),('idle',20),('shot','momentum'),('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=600)
e.sheet(T+'/o/t35.png',2)
