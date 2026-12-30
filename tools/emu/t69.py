# Main menu: each of the 60 tiles opens its function. Pages: the page follows the finger, slides on or back after the release, a tap still opens the function.
#   python t69.py [1]     1 = screen turned by 180 degrees
import sys
from emu import *
rot = len(sys.argv) > 1 and sys.argv[1] == '1'
e = Emu(); e.init(0); e.shots = []
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
e.stub('LCD_Get_Orientation', int(rot)); e.var('s_orient', int(rot), '<b')
opened = []
TILES = ['Measure_LCR_Proc P2_Coil P2_Core P3_Ferrite Quartz_proc P2_XtalSort P2_Filter Track_Proc P2_AmpGain P3_Attenuator '
         'GENERATOR_Window_Proc P2_SweepGen P2_RfLevel P2_FreqMeter P2_Harmonics P3_AudioGen P3_Scope P3_BandInfo P3_Calc P3_SelfTest'.split(),
         'PANVSWR2_Proc Single_Frequency_Proc MultiSWR_Proc Tune_SWR_Proc P2_AntReport P2_DipoleTrim P2_Feedpoint P2_Unun P2_StubMatch P2_TimeLog '
         'TDR_Proc P2_CableLoss P2_CableVf P2_CableZ0 P2_StubCut P3_Trap P3_Pattern P3_AbTest P3_BandNoise P3_Ncdxf'.split(),
         'SDR_Proc SPECTR_FindFreq AUDIOFFT_Proc P3_Dtmf P3_Aprs SSTV_Proc MORSE_Proc P3_RttyRx P3_Psk31 P3_CwTrainer '
         'SSTV_Tx P3_CwBeacon P3_RttyTx WeakSignal_Proc Reload_Proc USBD_Proc TETRIS_Proc CUBE_Proc Rotate MenuSettings'.split()]
for n in sum(TILES, []): e.stub(n, lambda q, n=n: opened.append(n) or 0)
X = lambda x: 479 - x if rot else x            # logical -> touch panel
Y = lambda y: 271 - y if rot else y
def drag(x0, x1, step=8, y=100, name=None):    # finger from x0 to x1; a shot in the middle
    r = []; d = step if x1 > x0 else -step; xs = list(range(x0, x1, d)) + [x1]
    for i, x in enumerate(xs):
        r.append(('press', X(x), Y(y)))
        if name and i == len(xs) // 2: r.append(('shot', name))
    return r + [('idle', 40), ('do', lambda q: ends.append(q.var('s_page')))]
ends = []
tap = lambda x, y: [('tap', X(x), Y(y)), ('idle', 30)]
sc = [('idle', 30), ('shot', 'page 1')]       # page 1 = the main one, in the middle, shown after start
sc += drag(400, 340, 3)                        # short and slow: back to page 1
sc += drag(400, 100, 8, name='left, half way') + [('shot', 'page 2')]
sc += drag(300, 140)                           # further left: nothing there
sc += tap(50, 230) + tap(430, 230)   # USB HS, CONFIG on page 2
sc += drag(100, 400, 8, name='right, half way') + [('shot', 'page 1 again')]
sc += [('press', X(50), Y(30)), ('press', X(55), Y(30)), ('press', X(58), Y(30)), ('idle', 30)]  # shaky tap: a tap
sc += drag(100, 400) + [('shot', 'page 3 (left)')] + tap(50, 230) + drag(100, 300)   # to the left page; nothing further
sc += drag(400, 100)
e.call('MainWnd', (), sc, tmo=110)
im = dict(e.shots)
same = im['page 1'] == im['page 1 again']
def cols(d, x0, x1, y0=6, y1=256):
    return [d[(y * W + x0) * 3:(y * W + x1) * 3] for y in range(y0, y1)]
def view(d):                                   # physical -> as seen
    return bytes(b for i in range(W * H - 1, -1, -1) for b in d[i * 3:i * 3 + 3]) if rot else d
p1 = view(im['page 1']); half = view(im['left, half way'])
# in the middle: columns shifted by one offset, the second page follows on the right
p2 = view(im['page 2'])
off = next((o for o in range(1, W) if cols(half, 0, W - o) == cols(p1, o, W) and cols(half, W - o, W) == cols(p2, 0, o)), None)
bar = cols(half, 0, W, 256, 272) == cols(p1, 0, W, 256, 272)
op = opened[:]; every = []
for page in (0, 1, 2):                         # all tiles, also at their edges
    e.var('s_page', page); opened.clear()
    e.call('MainWnd', (), [('idle', 3)] + sum([[('tap', X(10 + c * 93 + d), Y(6 + r * 64 + d // 2)), ('idle', 3)] for r in range(4) for c, d in zip(range(5), (1, 43, 85, 10, 60))], []), tmo=110)
    every.append(opened == TILES[page]); print('page', page, 'tiles', len(opened), 'as in the table', every[-1])
opened = op
print('page after each swipe', ends, 'opened', opened, 'offset', off, 'bar fixed', bar, 'same after return', same, 'stack', e.var('lcd_scr_stack_num'))
opaque = all(b'\xff\0\xff' * 20 not in d for d in im.values())   # emu.py paints transparent pixels magenta
ok = opaque and ends == [1, 2, 2, 1, 0, 0, 1] and opened == ['USBD_Proc', 'MenuSettings', 'PANVSWR2_Proc', 'P3_AudioGen'] and off and bar and same and all(every) and e.var('lcd_scr_stack_num') == 0
e.sheet(T + '/o/t69_%d.png' % rot, 2)
print('RESULT', 'OK' if ok else 'FAIL')
