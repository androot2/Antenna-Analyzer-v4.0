from emu import *
e=Emu(); e.init(0)
def jump(ms): return ('do', lambda q: setattr(q, 'tick', q.tick + ms))
sc=[('idle',3),jump(7000),('idle',2),('shot','text')]
# drag right with the cube in the start position, then flip it upside down (drag down a lot), then drag right again
for i in range(8): sc.append(('press',150+i*15,140))
sc+=[('idle',1),('shot','after right')]
sc+=[('idle',150)]
for i in range(14): sc.append(('press',240,40+i*14))
sc+=[('idle',1),('shot','after down')]
sc+=[('idle',150)]
sc+=[('shot','upside down')]
for i in range(8): sc.append(('press',150+i*15,140))
sc+=[('idle',1),('shot','right again')]
sc+=[('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=900)
e.sheet(T+'/o/t40.png',3)
