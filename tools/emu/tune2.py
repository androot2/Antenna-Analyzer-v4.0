from tune import *
rnd=random.Random(5); segs=[(0,1.0)]+keying(TXT,20,0,rnd)
for f in (612,740):
    d,_=run(segs,f,1000,1500,None,seed=3); print(f,'tone bin',d.tone,'=',F_LO+F_STEP*d.tone,'Hz', d.text[:60])
# fixed tone
class D2(Dec):
    pass
def noise_only(P):
    d,_=run([(0,30.0)],700,0,1500,P,seed=9); return len(d.text.replace(' ',''))
print('false chars in 30 s noise (base):',noise_only(None))
