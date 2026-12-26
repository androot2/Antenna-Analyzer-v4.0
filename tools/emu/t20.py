from emu import *
import math, struct, re, random
e=Emu(); e.init(0)
src=open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','Src','analyzer','config','config.h')).read()
body=src[src.index('typedef enum'):src.index('CFG_NUM_PARAMS')]
names=re.findall(r'^\s*(CFG_PARAM_\w+)',body,re.M)
PN=names.index('CFG_PARAM_IQ_NSAMPLES'); PW=names.index('CFG_PARAM_IQ_WINDOW')
G=dict(intf=0.0, fi=12000+700, noise=0.0, ph0=0.0)
def samp(q):
    buf=q.r(0); fr=q.r(1); d=bytearray()
    ph=random.uniform(0,2*math.pi)
    for i in range(fr):
        n1=random.gauss(0,G['noise']); n2=random.gauss(0,G['noise'])
        it=G['intf']*math.cos(2*math.pi*G['fi']/48000*i+ph)
        a=1000*math.cos(math.pi/2*i+math.radians(30))+it+n1
        b=2000*math.cos(math.pi/2*i)+it+n2
        d+=struct.pack('<hh',max(-32768,min(32767,int(a))),max(-32768,min(32767,int(b))))
    q.u.mem_write(buf,bytes(d)); return 0
e.stub('DSP_SampleBuf',samp)
f=lambda r: struct.unpack('<f',struct.pack('<I',e.u.reg_read(r)))[0]
def iq(ch):
    e.call('DSP_IQ',(ch,),[],tmo=20,quiet=1); return complex(f(UC_ARM_REG_S0),f(UC_ARM_REG_S1))
def run(n,win,trials):
    e.call('CFG_SetParam',(PN,n),[],tmo=5,quiet=1); e.call('CFG_SetParam',(PW,win),[],tmo=5,quiet=1)
    errs=[]; last=None
    for t in range(trials):
        e.call('DSP_Sample',(),[],tmo=30,quiet=1)
        a=iq(0); b=iq(1); last=(a,b)
        errs.append(abs(a/b - (1000/2000)*complex(math.cos(math.radians(-30)),math.sin(math.radians(-30))))/0.5)
    return last, (sum(x*x for x in errs)/len(errs))**0.5
random.seed(2)
print('-- clean tone')
for n in (96,192,768):
    for w in (0,1):
        (a,b),_=run(n,w,1)
        print(' N=%d %s  I |%.2f| %.2f deg  V |%.2f| %.2f deg'%(n,'Hann' if w else 'rect',abs(a),math.degrees(math.atan2(a.imag,a.real)),abs(b),math.degrees(math.atan2(b.imag,b.real))))
print('-- strong interferer 10x at +700 Hz: rms error of V/I')
G['intf']=10000
for n in (192,384):
    for w in (0,1):
        _,err=run(n,w,12); print(' N=%d %s  error %.2f %%'%(n,'Hann' if w else 'rect',100*err))
print('-- white noise only (sigma 2000): rms error of V/I')
G['intf']=0; G['noise']=2000
for w in (0,1):
    _,err=run(192,w,20); print(' N=192 %s  error %.2f %%'%('Hann' if w else 'rect',100*err))
