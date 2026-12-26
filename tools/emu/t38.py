from emu import *
e=Emu(); e.init(0)
def jump(ms): return ('do', lambda q: setattr(q, 'tick', q.tick + ms))
sc=[('idle',3)]
for k in range(8): sc+=[jump(4000),('idle',2),('shot','t+%ds'%(4*(k+1)))]
sc+=[('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=600)
e.sheet(T+'/o/t38.png',4)
