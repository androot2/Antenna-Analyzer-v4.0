# Generator: a tap on +1k steps once, holding it repeats; EXIT returns.
import re
from emu import *
H = open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','Src','analyzer','config','config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
IDX = names.index('CFG_PARAM_GEN_F')
e = Emu(); e.init(0); e.shots = []
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
F = []
def rd(s): F.append(s.r32(s.sym['g_cfg_array'] + 4 * IDX))
sc = [('idle', 30), ('do', rd), ('tap', 432, 133), ('idle', 30), ('do', rd), ('shot', 'one')]
sc += [('press', 432, 133)] * 40 + [('idle', 30), ('do', rd), ('shot', 'held')]
sc += [('tap', 38, 253), ('idle', 30)]
e.call('GENERATOR_Window_Proc', (), sc, tmo=240)
print('freqs', F, 'ticks', e.tick)
d1, d2 = F[1] - F[0], F[2] - F[1]
ok = d1 == 3000 and d2 == 40000  # one step per touch poll (3-poll tap, 40-poll hold), as HitTest did
e.sheet('o/t47.png', cols=2)
print('one tap +%d, held +%d ->' % (d1, d2), 'RESULT OK' if ok else 'RESULT FAIL')
