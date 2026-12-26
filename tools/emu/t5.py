from emu import *
import random, array
random.seed(1)
FS=15997.02
TAB={'A':'.-','B':'-...','C':'-.-.','D':'-..','E':'.','F':'..-.','G':'--.','H':'....','I':'..','J':'.---','K':'-.-','L':'.-..','M':'--','N':'-.','O':'---','P':'.--.','Q':'--.-','R':'.-.','S':'...','T':'-','U':'..-','V':'...-','W':'.--','X':'-..-','Y':'-.--','Z':'--..','0':'-----','1':'.----','2':'..---','3':'...--','4':'....-','5':'.....','6':'-....','7':'--...','8':'---..','9':'----.','?':'..--..','/':'-..-.','=':'-...-'}
def keying(text,wpm,jitter=0.0):
    d=1.2/wpm; out=[]  # list of (on, seconds)
    for w in text.split(' '):
        for i,c in enumerate(w):
            for j,s in enumerate(TAB[c]):
                L=d*(1 if s=='.' else 3)*(1+random.uniform(-jitter,jitter)); out.append((1,L))
                if j<len(TAB[c])-1: out.append((0,d*(1+random.uniform(-jitter,jitter))))
            if i<len(w)-1: out.append((0,3*d))
        out.append((0,7*d))
    return out
segs=[(0,1.0)]+keying('CQ CQ DE SP9ABC K',20)+[(0,1.5)]+keying('TEST 599 TU 73',30,0.1)+[(0,1.5)]+keying('SLOW 12 WPM',12,0.15)+[(0,1.5)]
import os
if os.environ.get('LONG'):
    segs=[(0,1.0)]+keying('CQ CQ CQ DE SP9ABC SP9ABC PSE K',25)+keying('SP9ABC DE DL1XYZ GM OM TNX FER CALL UR RST 599 599 NAME IS HANS QTH NR BERLIN HW CPY',25,0.1)+keying('RIG IS HOMEBREW ANT DIPOLE WX SUNNY TEMP 5C',25,0.1)+[(0,4.0)]
ftone=float(sys.argv[1]) if len(sys.argv)>1 else 740.0; amp=float(sys.argv[2]) if len(sys.argv)>2 else 3000; noise=float(sys.argv[3]) if len(sys.argv)>3 else 800
x=array.array('h'); env=0.0; ph=0.0; a=1/(0.004*FS)
for on,L in segs:
    for n in range(int(L*FS)):
        env+= a if on and env<1 else (-a if not on and env>0 else 0); env=min(1,max(0,env))
        ph+=2*math.pi*ftone/FS
        v=amp*env*math.sin(ph)+random.gauss(0,noise)+ 600*math.sin(ph*0.31)  # plus a hum
        x.append(max(-32767,min(32767,int(v))))
TOT=len(x); print('audio s',TOT/FS)
e=Emu(); e.init(0)
from elftools.elf.elffile import ELFFile
cur=None
for y in ELFFile(open(ELF,'rb')).get_section_by_name('.symtab').iter_symbols():
    t=y['st_info']['type']
    if t=='STT_FILE': cur=y.name; continue
    if cur and cur.endswith('morse.c') and y['st_info']['bind']=='STB_LOCAL' and t in('STT_FUNC','STT_OBJECT'): e.sym[y.name]=y['st_value']; e.size[y.name]=y['st_size']
print('morse s_dma',hex(e.sym['s_dma']),'dwp',hex(e.sym['dma_write_pos']))
DMA=49152; base=e.sym['s_dma']; st={'fr':0}
st['calls']=0
def dwp(q):
    st['calls']+=1
    n=min(int(sys.argv[5]) if len(sys.argv)>5 else 1024, TOT-st['fr'])
    if n<=0: n=1024; x.extend(array.array('h',[int(random.gauss(0,noise)) for _ in range(n)])); globals()['TOT']+=n
    while n>0:
        p=(st['fr']*2)%DMA; k=min(n,(DMA-p)//2)
        seg=x[st['fr']:st['fr']+k]; b=array.array('h',[0]*(2*k)); b[0::2]=seg; b[1::2]=seg
        q.u.mem_write(base+p*2,b.tobytes()); st['fr']+=k; n-=k
    return (st['fr']*2)%DMA
e.stub('dma_write_pos',dwp)
LOG=[]
fv=lambda n: struct.unpack('<f',e.u.mem_read(e.sym[n],4))[0]
TF={'t':float(e.tick)}
def gt(q):
    w=q.where(q.u.reg_read(UC_ARM_REG_LR))
    TF['t']+= 0.02 if w in ('lcd_end','dma2d_run') else 1.0
    q.tick=int(TF['t']); return q.tick
e.stub('HAL_GetTick',gt)
polls=int(TOT/1024)+40
if os.environ.get('SAVEOK'):
    SAVED=[]
    for n in ('f_open','f_lseek','f_close','f_mkdir'): e.stub(n,0)
    def fw(q): SAVED.append(bytes(q.u.mem_read(q.r(1),q.r(2)))); q.w32(q.r(3),q.r(2)); return 0
    e.stub('f_write',fw)
if os.environ.get('LONG'):
    e.call('MORSE_Proc',(),[('idle',polls*45//100),('shot','half'),('tap',150,250),('idle',polls*40//100),('shot','scrolled, tone tapped'),('tap',435,255),('idle',3),('shot','save'),('tap',440,22),('idle',3),('shot','clear')],tmo=1200)
else:
    e.call('MORSE_Proc',(),[('idle',polls//3),('shot','20 wpm'),('idle',polls//3),('shot','30 wpm'),('idle',polls-2*(polls//3)),('shot','12 wpm')],tmo=1200)
h=bytes(e.u.mem_read(e.sym['s_hist'],400)).split(b'\0')[0]; print('TEXT:',h.decode()); print('SCREEN:',[bytes(e.u.mem_read(e.sym['s_lines']+80*k,80)).split(b'\0')[0].decode() for k in range(4)])
print(st['calls'],st['fr'],e.tick); print('dot ms', struct.unpack('<f',e.u.mem_read(e.sym['s_dot'],4))[0], 'tone', e.var('s_tone'))
e.sheet(T+'/o/morse_%d%s.png'%(int(ftone),os.environ.get('LONG','')),2)
f=lambda n,c=1: struct.unpack('<%df'%c,e.u.mem_read(e.sym[n],4*c))
print('blk',e.var('s_blk'),'sig',f('s_sig'),'noise',f('s_noise'),'pos',struct.unpack('<2i',e.u.mem_read(e.sym['s_pos'],8)))
print('amp',[round(v,4) for v in f('s_amp',37)]); print('score',[round(v,4) for v in f('s_score',37)])
print('coef',[round(v,3) for v in f('s_coef',5)], 'win', [round(v,3) for v in f('s_win',4)])
print('dma', array.array('h',bytes(e.u.mem_read(base+20000,16))))

for l in LOG[:0]: print(l[0], l[1], 'len_ms=%.0f'%((l[1]-l[2])*8.0015) if l[0]=='key_up' else ('gap_ms=%.0f'%((l[1]-l[3])*8.0015) if l[0]=='key_down' else ''), 'dot',l[4], l[5])
open(T+'/o/x_%d_%d.raw'%(int(ftone),int(amp)),'wb').write(x.tobytes())

if os.environ.get('SAVEOK'): print('FILE:',b''.join(SAVED))
