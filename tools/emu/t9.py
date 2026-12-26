from emu import *
import math
e=Emu(); e.init(0)
REG=[0]*256
def wr(q): REG[q.r(1)]=q.r(2)&0xFF; return 0
def wrb(q):
    a=q.r(1); d=bytes(q.u.mem_read(q.r(2),q.r(3)))
    for i,b in enumerate(d): REG[a+i]=b
    return 0
def rd(q): return REG[q.r(1)]
e.stub('CAMERA_IO_Write',wr,1); e.stub('CAMERA_IO_WriteBulk',wrb,1); e.stub('CAMERA_IO_Read',rd,1)
for n in ('CAMERA_IO_Init','Sleep','DSP_GetIF'): e.stub(n,0,1)
CFG=lambda n: e.call('CFG_GetParam',(n,),[],tmo=5,quiet=1) if 0 else None
def cfg(name):
    import re
    src=open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','Src','analyzer','config','config.h')).read()
    return None
fx=None
def pll():
    p3=((REG[31]&0xF0)<<12)|(REG[26]<<8)|REG[27]; p1=((REG[28]&3)<<16)|(REG[29]<<8)|REG[30]; p2=((REG[31]&15)<<16)|(REG[32]<<8)|REG[33]
    return (p1+512+p2/p3)/128
def ms(b):
    p3=((REG[b+5]&0xF0)<<12)|(REG[b]<<8)|REG[b+1]; p1=((REG[b+2]&3)<<16)|(REG[b+3]<<8)|REG[b+4]; p2=((REG[b+5]&15)<<16)|(REG[b+6]<<8)|REG[b+7]
    rd=(REG[b+2]>>4)&7; d4=(REG[b+2]>>2)&3
    d=4 if d4==3 else (p1+512+p2/p3)/128
    return d*(1<<rd)
XT=None
for n in list(e.h):
    if 'si5351' in n.lower() or n in ('set_multisynth_alt','HS_SetPower'): e.stub(n,'real')
print([n for n in e.h if 'si' in n.lower()])
e.call('CFG_GetParam',(34,),[],tmo=5); MAXF=e.r(0); print('MAXF',MAXF)
for f in (1000000,3600000,7100000,14200000,28500000,50100000,145500000,435000000):
    hh=1 if f<=MAXF else (3 if f<=3*MAXF else 5); e.call('si5351_SetF0',(f//hh,),[],tmo=60); e.call('si5351_SetF2',(f//hh,),[],tmo=60)
    if XT is None:
        # xtal from the driver: f = xt*R/D for CLK0 at fundamental
        pass
    R0=pll(); D0=ms(42); 
    ok=e.call('FMMOD_Start',(f,5000),[],tmo=200)
    st=e.r(0)
    R1=pll(); D0b=ms(42); D2=ms(58)
    # points: apply the bytes of each s_tx[k] at offset
    base=e.sym['s_tx']; off=e.u.mem_read(e.sym['s_off'],6)[0]
    save=REG[:]
    fr=[]
    for k in range(6):
        t=bytes(e.u.mem_read(base+8*k,8)); 
        for i in range(off,6): REG[28+i]=t[1+i]
        fr.append(pll()/D0b)
    REG[:]=save
    # xtal: use ratio of carrier vs before (same xtal): f_out = xt*R/D
    h=hh; xt=(f//h)*D0/R0
    fo=[x*xt*h for x in fr]; c=sum(fo)/6
    # fundamental of the staircase: DFT at 1 kHz of ZOH sequence
    a=sum(fo[k]*complex(math.cos(2*math.pi*(k+.5)/6),-math.sin(2*math.pi*(k+.5)/6)) for k in range(6))*2/6
    dev=abs(a)*math.sin(math.pi/6)/(math.pi/6)
    carrier_now=R1/D0b*xt*h
    print(f'{f/1e6:9.3f} MHz start={st} PLL {R0*xt/1e6 if h==1 else R0:.2f}->{R1:.3f} D {D0:.4f}->{D0b:.4f} CLK2 {D2:.4f} carrier err {carrier_now-f:+.2f} Hz  dev(1kHz) {dev:7.1f} Hz  bytes/write {6-off}  step min..max {min(fo)-f:+.0f}..{max(fo)-f:+.0f}')
    # ISR once
    e.call('TIM7_IRQHandler',(),[],tmo=5)
    print('   ISR: NDTR',e.r32(0x400260A0+4),'CR2',hex(e.r32(0x40005404)),'TIM7 ARR',e.r32(0x4000142C))
    e.call('FMMOD_Stop',(),[],tmo=50)
    print('   after stop carrier err %+.3f Hz'%(pll()/ms(42)*xt*h-f))
