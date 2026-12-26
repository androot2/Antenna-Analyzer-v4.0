from tune import *
import sys, itertools
from tune2 import noise_only
part=int(sys.argv[1])
G=list(itertools.product((2.5,3.0,4.0),(0.45,0.55),(0.3,0.4),(2,3),(0,1)))
out=[]
for i,(snr,hi,lo,deb,c) in enumerate(G):
    if i%4!=part: continue
    P=dict(snr=snr,hi=hi,lo=lo,deb=deb,center=c)
    fa=noise_only(P); sc=score(P)
    out.append((round(sc+fa/100,4),round(sc,4),fa,P)); print(out[-1],flush=True)
