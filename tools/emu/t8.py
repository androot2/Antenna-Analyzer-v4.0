from emu import *
import array, wave
e=Emu(); e.init(0)
for n in ('wm8994_SetMute','AUDIO_IO_Write'): e.stub(n,0)
SAIA=0x40015C04; ST4=0x40026470  # SAI2_Block_A CR1, DMA2_Stream4
e.w32(SAIA, 1<<16)   # master TX, enabled
e.call('SND_Start',(48000,),[],tmo=60)
def rd(n): return array.array('h',bytes(e.u.mem_read(e.r32(ST4+12),n*4)))[0::2]
def state(): return e.r32(ST4), e.r32(ST4+4)//2, hex(e.r32(ST4+12))
out=array.array('h')
e.call('SND_Play',(0,),[],tmo=60); print('click',state()); click=rd(e.r32(ST4+4)//2); out+=click+array.array('h',[0]*4800)
e.w32(ST4,e.r32(ST4)&~1); e.call('SND_Play',(1,),[],tmo=60); tick=rd(e.r32(ST4+4)//2); out+=tick+array.array('h',[0]*4800)
# mix: second click 40 ms after the first (DMA has sent 1920 frames: NDTR set by hand)
e.w32(ST4,e.r32(ST4)&~1); e.call('SND_Play',(0,),[],tmo=60); n=e.r32(ST4+4)//2; e.w32(ST4+4,(n-1920)*2)
e.call('SND_Play',(0,),[],tmo=60); mix=rd(e.r32(ST4+4)//2); out+=click[:1920]+mix+array.array('h',[0]*4800)
print('mix len',len(mix),'max jump at join',abs(mix[0]-click[1919]))
# tone 440 for 0.3 s, then 700, then 1000, then off; emulate the DMA position
def play_tone(f,sec):
    if f==440: e.w32(ST4,e.r32(ST4)&~1)
    e.call('SND_Tone',(f,),[],tmo=60); n=e.r32(ST4+4)//2; buf=rd(n); tot=int(sec*48000)
    seq=(buf*(tot//n+2))[:tot]; e.w32(ST4+4,(n-tot%n)*2); return seq
t=array.array('h')
for f in (440,560,700,1000): t+=play_tone(f,0.3)
e.call('SND_ToneOff',(),[],tmo=60); t+=rd(e.r32(ST4+4)//2)
jumps=[abs(t[i+1]-t[i]) for i in range(len(t)-1)]; print('tone max sample step',max(jumps),'(sine 1000 Hz @0.26 FS max step ~',int(32767*0.26*1.24*2*3.1416*1000/48000),')')
out+=t+array.array('h',[0]*4800)
# every click: CR EN bit, circular off
w=wave.open(T+'/o/sounds.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(out.tobytes()); w.close()
print('click len ms',len(click)/48,'peak',max(click),'last',click[-1],'tick len',len(tick)/48,'peak',max(tick))
