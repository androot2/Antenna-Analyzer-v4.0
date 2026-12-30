# HW, OSL and S21 calibration windows: SAVE appears only after the measurement and only it stores the file,
# a tap on "Done" (HW, S21) does nothing, CANCEL with unsaved results asks first (also during a scan),
# a stored calibration is shown as "Done" on entry, an OSL older than the HW calibration as "Repeat".
#   python t68.py [HW|OSL|S21]    one window only (they can run at the same time)
import os, re, struct, sys
from emu import *
T = os.path.dirname(os.path.abspath(__file__))
H = open(os.path.join(T, '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
e = Emu(); e.init(0); e.shots = []
sym = lambda n: next(s for s in e.sym if s == n or s.startswith(n + '.'))
n = dict(points=0, saved=0, loaded=0, asked=0)
def count(k, ret):
    def f(q): n[k] += 1; return ret
    return f
e.stub('DSP_Measure', count('points', 0)); e.stub('DSP_MeasureTrack', count('points', 0.5))
e.stub('DSP_MeasuredZ', 50 + 0j)
RAW = 0xFFFFFFFF; mark = [None]                # repeat.bin (kind CAL_RAW): bit mask of the OSL files to repeat
def save(q):                                   # osl_save(path, kind, data, ...)
    if q.r(1) == RAW: mark[0] = struct.unpack('<H', q.u.mem_read(q.r(2), 2))[0]
    else: n['saved'] += 1
    return 0
def load(q):
    if q.r(1) != RAW: n['loaded'] += 1; return 1   # 1: no file
    if mark[0] is None: return 1
    q.u.mem_write(q.r(2), struct.pack('<H', mark[0])); return 0
e.stub(sym('osl_save'), save); e.stub(sym('osl_load'), load)
e.stub('WARNING_ASK', count('asked', 'real'))
N = 101                                        # points of a scan (short band: fast)
SCAN = ('idle', 130)
CANCEL, SAVE, YES, NO = ('tap', 30, 22), ('tap', 440, 22), ('tap', 140, 204), ('tap', 340, 204)
HW = ('tap', 240, 169); STEP = [('tap', 240, 78 + 58 * i) for i in range(3)]; S = [('tap', 240, 85), ('tap', 240, 161)]
ok = True
def run(name, fn, script, want, stored=0, before=None, after=None):   # before, after: repeat.bin
    global ok
    if len(sys.argv) > 1 and not name.startswith(sys.argv[1]): return
    # every time: OSL_CalWnd ends with CFG_Init (defaults here)
    for p, v in (('BAND_FMIN', 140000000), ('BAND_FMAX', 150000000), ('OSL_SELECTED', 0), ('OSL_NSCANS', 9)):
        e.call('CFG_SetParam', (names.index('CFG_PARAM_' + p), v), quiet=True)
    for k in n: n[k] = 0
    e.var('osl_err_loaded', stored or fn == osl); e.var('osl_file_loaded', 0); e.var('osl_file_status', stored, '<B')
    e.var('osl_tx_loaded', stored); e.var('WorkBuffMode', 2 if stored else 0); e.var('osl_txCorr', e.sym['WORK_BUFF'])
    e.u.mem_write(e.sym['WORK_BUFF'], struct.pack('<2f', 1, 0.1 if stored else 0))
    mark[0] = before
    s = [('idle', 3)]
    for x in script: s += [('shot', name + ': ' + x) if isinstance(x, str) else x, ('idle', 3)]
    e.call(fn, (), s, tmo=100, quiet=True)
    got = (round(n['points'] / N, 1), n['saved'], n['loaded'], n['asked'], 0 if e.done else 1)
    good = got == want and mark[0] == after; ok &= good
    print('%-22s (scans, saved, loaded, asked, closed) %s %s' % (name, got, 'ok' if good else 'FAIL, want %s' % (want,)), 'repeat.bin', mark[0], flush=True)
hw, osl, s21 = 'OSL_CalErrCorr', 'OSL_CalWnd', 'OSL_CalTXCorr'
run('HW stored',      hw, ['entry', SAVE, CANCEL], (0, 0, 0, 0, 1), 1)
run('HW Done+SAVE',   hw, [HW, SCAN, 'measured', HW, SCAN, SAVE], (1, 1, 0, 0, 1), after=0xFFFF)
run('HW CANCEL',      hw, [HW, SCAN, CANCEL, 'question', NO, 'after NO', CANCEL, YES], (1, 0, 1, 2, 1), 1)
run('OSL stored',     osl, ['entry', SAVE, CANCEL], (0, 0, 0, 0, 1), 1)
run('OSL repeat',     osl, [STEP[0], SCAN, 'one', STEP[1], SCAN, STEP[2], SCAN, 'all', SAVE], (3, 1, 0, 0, 1), 1)
run('OSL Repeat',     osl, ['entry', STEP[0], SCAN, STEP[1], SCAN, STEP[2], SCAN, SAVE], (3, 1, 0, 0, 1), 1, 0xFFFF, 0xFFFE)
run('OSL Repeat CANCEL', osl, [STEP[0], SCAN, CANCEL, YES], (1, 0, 1, 1, 1), 1, 0xFFFF, 0xFFFF)
run('OSL CANCEL scan', osl, [STEP[0], SCAN, STEP[1], ('idle', 30), CANCEL, 'question', NO, SCAN, 'after NO', CANCEL, YES], (2, 0, 1, 2, 1))
run('S21 stored',     s21, ['entry', SAVE, S[1], 'step 2', ('tap', 240, 204), CANCEL], (0, 0, 0, 0, 1), 1)
run('S21 both',       s21, ['entry', S[0], SCAN, 'one', S[0], SCAN, S[1], SCAN, 'both', S[1], SCAN, SAVE], (2, 1, 1, 0, 1))
run('S21 one+SAVE',   s21, [S[0], SCAN, SAVE], (1, 1, 1, 0, 1))
run('S21 CANCEL',     s21, [S[0], SCAN, CANCEL, YES], (1, 0, 1, 1, 1))
ok &= e.var('CLK2_drive', f='<B') == 3
e.sheet(os.path.join(T, 'o', 't68%s.png' % ''.join(sys.argv[1:])), 3)
print('RESULT', 'OK' if ok else 'FAIL')
