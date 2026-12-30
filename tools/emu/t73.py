# FIND SIGNAL: the range entered with FREQ is stored in the configuration and used at the next start.
from emu import *
import manual as m
e = m.new(); e.stub('DSP_SampleBuf', 0)
get = lambda n: struct.unpack('<I', bytes(e.u.mem_read(e.sym['g_cfg_array'] + 4 * m.P(n), 4)))[0]
def entry(q): q.w32(q.r(0), 7000); q.u.mem_write(q.r(1), b'\x06'); return 1       # 7 MHz, index 6 = 200 kHz
low = []
e.stub('PanFreqWindow', entry)
look = ('do', lambda q: low.append((q.var('lower'), q.var('upper'))))
e.call('SPECTR_FindFreq', (), [('idle', 5), look, ('tap', 220, 252), ('idle', 10), look], tmo=60)
kept = get('FIND_F'), get('FIND_SPAN')
e.cfg('FIND_F', 14000); e.cfg('FIND_SPAN', 400)
e.call('SPECTR_FindFreq', (), [('idle', 5), look, ('shot', 'start')], tmo=60)
print('ranges', low, 'stored', kept)
ok = low == [(3500000, 3900000), (7000000, 7200000), (14000000, 14400000)] and kept == (7000, 200)
e.sheet(T + '/o/t73.png', 1)
print('RESULT', 'OK' if ok else 'FAIL')
