# Screen survey: open each scenario in a fresh emulator, save raw shots.
#   python t46.py TAG name [name...]
import sys, os
from emu import *
SC = {}
for r in range(4):
    for c in range(5):
        SC['tile%d%d' % (r, c)] = [(10 + c * 93 + 43, 6 + r * 64 + 29)]
        SC['tile2%d%d' % (r, c)] = SC['tile%d%d' % (r, c)]   # page 2
SC['set_colours'] = [(425, 225), (80, 80)]
SC['set_config'] = [(425, 225), (240, 80)]
SC['set_calib'] = [(425, 225), (400, 80)]
SC['set_battery'] = [(425, 225), (80, 155)]
SC['set_datetime'] = [(425, 225), (240, 155)]
SC['main'] = []
tag = sys.argv[1]
for name in sys.argv[2:]:
    if name == 'tile233': continue  # FLIP: covered by t34
    e = Emu(); e.init(0); e.shots = []
    for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
    e.var('s_page', 1 + (name.startswith(('set_', 'tile2')) and len(name) != 6))
    sc = [('idle', 150), ('shot', 'menu')]
    for i, (x, y) in enumerate(SC[name]): sc += [('tap', x, y), ('idle', 150), ('shot', 'open%d' % i)]
    sc += [('tap', 440, 250), ('idle', 150), ('shot', 'touched')]
    e.call('MainWnd', (), sc, tmo=240, quiet=True)
    for k, (n, img) in enumerate(e.shots):
        open('o/t46/%s_%s_%d.raw' % (tag, name, k), 'wb').write(img)
    print(name, 'shots', len(e.shots), flush=True)
