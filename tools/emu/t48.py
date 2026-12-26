# Screens converted from TEXTBOX: sweep menu 2, snapshots, Quartz
from emu import *
e = Emu(); e.init(0); e.shots = []
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
sc = [('idle', 60), ('shot', 'swr menu1'), ('tap', 118, 254), ('idle', 60), ('shot', 'swr menu2'),
      ('tap', 198, 254), ('idle', 60), ('shot', 'STORE'), ('tap', 38, 254), ('idle', 30)]
e.call('PANVSWR2_Proc', (), sc, tmo=300)
e.call('Reload_Proc', (), [('idle', 40), ('shot', 'snapshots'), ('tap', 40, 250), ('idle', 20)], tmo=120)
e.call('Quartz_proc', (), [('idle', 40), ('shot', 'quartz'), ('tap', 30, 250), ('idle', 20)], tmo=120)
e.sheet('o/t48.png', cols=3)
