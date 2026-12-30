from emu import *
import random, array
random.seed(1)
FS=15997.02
e=Emu(); e.init(0)
from elftools.elf.elffile import ELFFile
cur=None
for y in ELFFile(open(ELF,'rb')).get_section_by_name('.symtab').iter_symbols():
    t=y['st_info']['type']
    if t=='STT_FILE': cur=y.name; continue
    if cur and cur.endswith('audiofft.c') and y['st_info']['bind']=='STB_LOCAL' and t in('STT_FUNC','STT_OBJECT'): e.sym[y.name]=y['st_value']; e.size[y.name]=y['st_size']
DMA=49152; base=e.sym['SPEC_dma']; st={'fr':0,'ph':[0.0,0.0,0.0]}
# test signal: 1000 Hz at -20 dBFS on L, 2500 Hz at -40 dBFS on both, a sweep 300..7000 Hz at -30 dBFS, noise -70 dBFS
def sample(n):
    t=n/FS; p=st['ph']
    p[0]+=2*math.pi*1000/FS; p[1]+=2*math.pi*2500/FS
    fs=300+ (n%int(FS*6))/(FS*6)*6700; p[2]+=2*math.pi*fs/FS
    c=32768*(0.01*math.sin(p[1])+0.0316*math.sin(p[2])*(1 if (n//int(FS*0.5))%2==0 else 0)+random.gauss(0,0.0003))
    return int(c+32768*0.1*math.sin(p[0])), int(c)
def dwp(q):
    n=1024
    b=array.array('h',[0]*(2*n))
    for i in range(n):
        l,r=sample(st['fr']+i); b[2*i]=max(-32767,min(32767,l)); b[2*i+1]=max(-32767,min(32767,r))
    p=(st['fr']*2)%DMA
    q.u.mem_write(base+p*2,b.tobytes()); st['fr']+=n
    return (st['fr']*2)%DMA
e.stub('dma_write_pos',dwp)
TF={'t':float(e.tick)}
def gt(q):
    w=q.where(q.u.reg_read(UC_ARM_REG_LR))
    TF['t']+= 0.02 if w in ('lcd_end','dma2d_run') else 1.0
    q.tick=int(TF['t']); return q.tick
e.stub('HAL_GetTick',gt)
for n in ('BSP_AUDIO_IN_Init','BSP_AUDIO_IN_Record','BSP_AUDIO_IN_Stop'): e.stub(n,0)
e.call('AUDIOFFT_Proc',(),[('idle',60),('shot','L+R 0-8k'),('tap',300,80,2),('idle',4),('shot','cursor 2500'),('tap',170,20),('idle',40),('shot','0-4k'),
  ('tap',100,20),('idle',30),('shot','mic 1 (L)'),('tap',355,20),('tap',235,20),('idle',30),('shot','peak, 80 dB'),('tap',240,200),('idle',5),('shot','paused'),('tap',30,20)],tmo=1200)
print('frames',st['fr'],'floor',struct.unpack('<f',e.u.mem_read(e.sym['s_floor'],4)))
e.sheet(T+'/o/afft.png',2)
