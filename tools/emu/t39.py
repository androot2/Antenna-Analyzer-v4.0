from emu import *
import sys
e=Emu(); e.init(0)
ori=int(sys.argv[1])
e.call('LCD_Set_Orientation',(ori,),quiet=True)
def jump(ms): return ('do', lambda q: setattr(q, 'tick', q.tick + ms))
sc=[('idle',3),jump(9000),('idle',2),('shot','start')]
# fast drag right and down
for i in range(12): sc.append(('press',200+i*18,100+i*9))
sc+=[('idle',1),('shot','spin1'),('idle',1),('shot','spin2'),('idle',1),('shot','spin3'),('idle',6),('shot','spin9')]
sc+=[('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=900)
e.sheet(T+'/o/t39_%d.png'%ori,3)
