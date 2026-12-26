from sim import *
import difflib, itertools
TXT='CQ CQ DE SP9ABC SP9ABC PSE K SP9ABC DE DL1XYZ GM OM TNX FER CALL UR RST 599 NAME HANS QTH BERLIN HW CPY'
def cer(a,b):
    sm=difflib.SequenceMatcher(None,a.strip(),b.strip()); return 1-sm.ratio()
CASES=[(w,j,a,n,f) for w in (12,20,30,40) for j in (0.0,0.15) for (a,n) in ((3000,500),(1500,1500),(1000,1500)) for f in (612,740)]
def score(P,verbose=False):
    tot=0; rows=[]
    for i,(w,j,a,n,f) in enumerate(CASES):
        rnd=random.Random(i); segs=[(0,1.0)]+keying(TXT,w,j,rnd)+[(0,1.0)]
        d,_=run(segs,f,a,n,P,seed=i); c=cer(d.text,TXT); tot+=c; rows.append((w,j,a,n,f,round(c,3)))
    if verbose:
        for r in rows: print(r)
    return tot/len(CASES)
if __name__=='__main__':
    print('base', round(score(None,True),4))
