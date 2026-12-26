from tune import *
from tune2 import noise_only
import sys
def after(P):
    n=0
    for i,(a,nz) in enumerate(((3000,800),(3000,300),(1500,1500))):
        rnd=random.Random(i); segs=[(0,1.0)]+keying('CQ DE SP9ABC K',20,0,rnd)+[(0,15.0)]
        d,_=run(segs,700,a,nz,P,seed=i); t=d.text.strip(); n+=len(t.replace(' ',''))-len('CQDESP9ABCK')
    return n
for fd in [float(v) for v in sys.argv[1:]]:
    P=dict(fastdec=fd) if fd else None
    print(fd,'extra chars after signal:',after(P),'CER',round(score(P),4),'noise-only',noise_only(P),flush=True)
