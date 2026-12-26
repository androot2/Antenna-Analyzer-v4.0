from emu import *
e=Emu(); e.init(0)
def jump(ms): return ('do', lambda q: setattr(q, 'tick', q.tick + ms))
sc=[('idle',3)]
for k in range(4): sc+=[jump(2500),('idle',2),('shot','t+%.1fs'%(2.5*(k+1)))]
sc+=[('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=900)
print('lines', e.var('s_th')//34)
e.sheet(T+'/o/t43.png',2)
