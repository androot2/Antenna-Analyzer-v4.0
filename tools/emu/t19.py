from emu import *
import math, struct, re, random
e=Emu(); e.init(0)
src=open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','Src','analyzer','config','config.h')).read()
body=src[src.index('typedef enum'):src.index('CFG_NUM_PARAMS')]
P=re.findall(r'^\s*(CFG_PARAM_\w+)',body,re.M).index('CFG_PARAM_IQ_NSAMPLES')
random.seed(1)
def samp(q):
    buf=q.r(0); fr=q.r(1); d=bytearray()
    for i in range(fr):
        a=1000*math.cos(math.pi/2*i+math.radians(30))+random.gauss(0,200)
        b=2000*math.cos(math.pi/2*i)+random.gauss(0,200)
        d+=struct.pack('<hh',int(a),int(b))
    q.u.mem_write(buf,bytes(d)); return 0
e.stub('DSP_SampleBuf',samp)
f=lambda r: struct.unpack('<f',struct.pack('<I',e.u.reg_read(r)))[0]
for n in (96,192,384,768,182):
    e.call('CFG_SetParam',(P,n),[],tmo=5,quiet=1)
    e.call('DSP_NSamples',(),[],tmo=5,quiet=1); used=e.r(0)
    e.call('DSP_Sample',(),[],tmo=20,quiet=1)
    r=[]
    for ch in (0,1):
        e.call('DSP_IQ',(ch,),[],tmo=20,quiet=1); z=complex(f(UC_ARM_REG_S0),f(UC_ARM_REG_S1)); r.append(z)
    print(n,'->',used,' ch0 |%.1f| %.1f deg   ch1 |%.1f| %.1f deg'%(abs(r[0]),math.degrees(math.atan2(r[0].imag,r[0].real)),abs(r[1]),math.degrees(math.atan2(r[1].imag,r[1].real))))
