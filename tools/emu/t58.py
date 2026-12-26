# L/C calibration: entering the L/C meter without a calibration file says that it has its
# own calibration; .lc files get the KCAL header; an old .lc (no header) is used with advice.
import os, re, struct
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
e = Emu(); e.init(0); e.shots = []
import unicorn.arm_const as A
tc = []                                        # texts of UI_TextC (hooked before any code runs: Unicorn caches translated code)
def utc(q):
    tc.append(q.cstr(q.r32(q.u.reg_read(A.UC_ARM_REG_SP) + 4))); return 'real'
e.stub('UI_TextC', utc)
e.stub('FONT_Write_RightAlign', lambda q: tc.append('VALUE') or 'real')   # the result in the bar
last = lambda: next((t for t in reversed(tc) if t in ('VALUE', 'Out of range')), None)
e.call('CFG_SetParam', (P('LC_OSL_SELECTED'), 0), quiet=True)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-46s %-40s %s' % (name, info, 'OK' if good else 'FAIL'))
FSIZE = 512 + 12
files, st = {}, {}
def f_open(q):
    path = q.cstr(q.r(1)); st['path'] = path; st['pos'] = 0
    if q.r(2) & 0x08: files[path] = b''
    if path not in files: return 4
    q.w32(q.r(0) + FSIZE, len(files[path])); return 0
def f_write(q):
    files[st['path']] += bytes(q.u.mem_read(q.r(1), q.r(2))); q.w32(q.r(3), q.r(2)); return 0
def f_read(q):
    d = files[st['path']][st['pos']:st['pos'] + q.r(2)]; st['pos'] += len(d)
    q.u.mem_write(q.r(1), d); q.w32(q.r(3), len(d)); return 0
e.stub('f_open', f_open); e.stub('f_write', f_write); e.stub('f_read', f_read)
warns = []
e.stub('WARNING', lambda q: warns.append((q.cstr(q.r(0)), q.cstr(q.r(1)))) or 0)
e.stub('DSP_MeasureLC', 0); e.stub('DSP_MeasuredZ', lambda q: complex(10, -34))
def load():
    warns.clear(); e.call('LC_OSL_LoadFromFile', quiet=True); return e.u.reg_read(UC_ARM_REG_R0)

# 1) no file: the L/C meter says it needs its own calibration
e.call('Measure_LCR_Proc', (), [('idle', 30)], tmo=120, quiet=True)
check('no .lc: "No L/C calibration" at entry', any(w[0] == 'No L/C calibration' for w in warns), str([w[0] for w in warns]))
# 2) calibration saved with the header, loads back silently
e.w32(e.sym['lc_cal_status'], 7)
e.call('LC_OSL_Save', tmo=120, quiet=True)
path = next((k for k in files if k.endswith('A.lc')), None)
hdr = struct.unpack('<IHHIIIIIII', files[path][:36]) if path else None
check('.lc saved with header (KCAL, L/C, 0.1-30 MHz)', hdr and hdr[0] == 0x4C41434B and hdr[2] == 3 and hdr[3] == 100000 and hdr[4] == 30000000, str(hdr))
check('.lc with header loads, no message', load() == 0 and not warns, str(warns))
# 3) old .lc (no header, right size): used, advice without the band "Now" line
files[path] = files[path][36:]
check('old .lc: used', load() == 0)
check('old .lc: advice, no "Now" line', len(warns) == 1 and warns[0][0] == 'Old calibration files' and 'Now' not in warns[0][1]
      and 'L/C A.lc: old format, used' in warns[0][1], repr(warns))
# 4) measuring: open probe in L mode -> "Out of range" (was some uH), 2 uH and 470 pF measured
import math, cmath
dut = {'z': None}; fl = [10000000]
def mlc(q): fl[0] = q.r(0); return 0
e.stub('DSP_MeasureLC', mlc)
e.stub('GEN_GetLastFreq', lambda q: fl[0])
e.stub('DSP_MeasuredZ', lambda q: dut['z'](fl[0]))
e.stub('WARNING', 0)
e.call('CFG_SetParam', (P('LC_INDEX'), 2), quiet=True)            # 10 - 15 MHz
def run(mode, z, name, extra=()):
    e.u.mem_write(e.sym['LC_Mode'], bytes([mode])); dut['z'] = z
    e.call('Measure_LCR_Proc', (), [('idle', 400)] + list(extra) + [('shot', name)], tmo=600, quiet=True)
mode = lambda: e.u.mem_read(e.sym['LC_Mode'], 1)[0]
coil = lambda f: complex(1, 2 * math.pi * f * 2e-6)
cap = lambda f: complex(0.5, -1 / (2 * math.pi * f * 470e-12))
tc.clear()
run(0, lambda f: complex(20, 2 * math.pi * f * 46e-6), 'open probe, L mode')
tc.clear()
run(2, coil, 'AUTO, 2 uH')
check('AUTO finds the coil', e.r32(e.sym['s_kind']) == 0)
run(2, cap, 'AUTO, 470 pF')
check('AUTO finds the capacitor', e.r32(e.sym['s_kind']) == 1)
run(1, cap, 'C mode, CONFIG panel open', [('tap', 420, 254), ('idle', 30)])
check('CONFIG opens the panel', e.r32(e.sym['s_cfgOpen']) == 1)
seq = []
e.w32(e.sym['s_cfgOpen'], 0)
run(2, coil, 'after MODE x1 (L)', [('tap', 180, 254), ('idle', 5), ('do', lambda q: seq.append(mode())), ('tap', 180, 254), ('idle', 5),
                                   ('do', lambda q: seq.append(mode())), ('tap', 180, 254), ('idle', 5), ('do', lambda q: seq.append(mode()))])
check('MODE: AUTO -> L -> C -> AUTO', seq == [0, 1, 2], str(seq))
e.sheet(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'o', 't58.png'), 1)

print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
