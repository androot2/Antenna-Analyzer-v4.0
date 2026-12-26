exec(open('t21.py').read().split("sc=[")[0])
SW=[0,0]
def meas2(q):
    f=q.r(0)
    if f < F[0] - 100000: SW[0]+=1
    SH[0]=0.4 if SW[0]%2 else 0.0
    F[0]=f; q.tick+=5; return 0
e.stub('DSP_Measure',meas2)
sc=[('idle',5),('tap',368,258),('idle',200)]+[x for k in range(8) for x in (('idle',4),('shot','t%d'%k))]+[('tap',368,258),('idle',20),('tap',25,258),('idle',10)]
e.call('PANVSWR2_Proc',(),sc,tmo=2500)
print('sweeps',SW[0])
e.sheet(T+'/o/cbox6.png',2)
