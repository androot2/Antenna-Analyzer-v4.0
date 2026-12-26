from emu import *
e=Emu(); e.init(0)
sc=[]
for k in range(8): sc+=[('idle',9),('shot','f%d'%(k*10))]
sc+=[('tap',50,25)]
e.call('CUBE_Proc',(),sc,tmo=600)
e.sheet(T+'/o/t37.png',4)
