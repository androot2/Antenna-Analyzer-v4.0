from emu import *
import math, struct
e=Emu(); e.init(0)
import os; T=os.path.dirname(os.path.abspath(__file__))
LO=[0]; FSIG=3651200; N=[0]
def setlo(q): LO[0]=q.r(0); return 0
def samp(q):
    buf=q.r(0); fr=q.r(1); N[0]+=1
    df=abs(LO[0]-FSIG); a=3000 if df<22000 else 0
    d=bytearray()
    for i in range(fr):
        v=int(a*math.cos(2*math.pi*df*i/48000)+20*math.sin(i*1.7))
        d+=struct.pack('<hh',v,v//3)
    q.u.mem_write(buf,bytes(d)); return 0
e.stub('GEN_SetLOFreq',setlo); e.stub('DSP_SampleBuf',samp)
e.call('SPECTR_FindFreq',(),[('idle',20),('shot','start'),('tap',415,252),('idle',60),('shot','Spectrum'),('tap',36,252),('idle',20),('tap',65,178),('idle',80),('shot','One band'),('tap',36,252),('idle',20)],tmo=1500)
print('samples',N[0],'err',e.err)
e.sheet(T+'/o/findsig.png',3)
