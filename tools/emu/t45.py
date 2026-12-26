from emu import *
import wave, array
e=Emu(); e.init(0)
e.var('BeepOn1',1); e.var('s_ready',1); e.var('s_rate',48000)
e.w32(0x40015C04, 1<<16)                    # SAI2 block A: enabled, master TX
e.w32(0x40026470+0xC, e.sym['s_buf'])       # DMA2 stream 4 M0AR = s_buf[0]: output is ours
e.call('SND_MusicStart',(e.sym['s_fanfare'],),tmo=600)
RING=16384; out=array.array('h', bytes(e.u.mem_read(e.sym['s_ring'],(RING-256)*4)))[0::2]
for k in range(110):  # 110 x 341 ms = 37.5 s
    e.var('s_wpos',0); e.call('music_fill',(RING,),tmo=600,quiet=True)
    d=array.array('h',bytes(e.u.mem_read(e.sym['s_ring'],RING*4))); out.extend(d[0::2])
w=wave.open(T+'/fanfare.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(out.tobytes()); w.close()
pk=max(abs(x) for x in out); clip=sum(1 for x in out if abs(x)>=32767)
print('seconds %.1f peak %d (%.1f dBFS) clipped %d'%(len(out)/48000, pk, 20*__import__('math').log10(pk/32767), clip))
