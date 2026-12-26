# OSL calibration math: a fixture with known error terms (directivity e00,
# source match e11, tracking, all changing with frequency) is "measured" with
# SHORT / LOAD / OPEN, OSL_Calculate runs, then OSL_CorrectZ must give back the
# true Z at grid points, between them and at the 150 MHz step change.
# Also: a calibration file of another size is not loaded (and warns once).
import os, re, struct, cmath
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)

e = Emu(); e.init(0)
ok = []
def check(name, good, info=''):
    ok.append(good); print('%-46s %-34s %s' % (name, info, 'OK' if good else 'FAIL'))
def cfg(n, v):
    e.call('CFG_SetParam', (P(n), v), quiet=True)

FMAX = 450000000
cfg('BAND_FMAX', FMAX); cfg('BAND_FMIN', 100000); cfg('OSL_SELECTED', 0)
cfg('OSL_RLOAD', 50); cfg('OSL_RSHORT', 5); cfg('OSL_ROPEN', 500); cfg('OSL_NSCANS', 1)
warns = []
e.stub('WARNING', lambda q: warns.append(q.cstr(q.r(0))) or 0)

G = lambda z: (z - 50) / (z + 50)
Z = lambda g: 50 * (1 + g) / (1 - g)
def fixture(f):                              # error terms of a imperfect bridge + cable
    x = f / FMAX
    e00 = 0.05 + 0.03j * x
    e11 = 0.1 - 0.05j + 0.05 * x
    trk = (0.9 + 0.1j) * cmath.exp(-1j * cmath.pi * x)
    return e00, e11, trk
def measured(f, z):                          # what the bridge reports for a true load z
    e00, e11, trk = fixture(f); g = G(z)
    return Z(e00 + trk * g / (1 - e11 * g))

state = {'f': 0, 'z': 50}
def dsp_measure(q): state['f'] = q.r(0); return 0
e.stub('DSP_Measure', dsp_measure)
e.stub('DSP_MeasuredZ', lambda q: complex(measured(state['f'], state['z'])))
# a fake SD card that keeps the bytes written (one file open at a time, as _FS_LOCK)
FSIZE = 512 + 12                             # offsetof(FIL, fsize), _FS_TINY 0, _MAX_SS 512
files, written = {}, {}
def f_open(q):
    path = q.cstr(q.r(1)); state['path'] = path; state['pos'] = 0
    if q.r(2) & 0x08:                        # FA_CREATE_ALWAYS
        files[path] = b''
    if path not in files:
        return 4                             # FR_NO_FILE
    q.w32(q.r(0) + FSIZE, len(files[path])); return 0
def f_write(q):
    p = state['path']; files[p] += bytes(q.u.mem_read(q.r(1), q.r(2)))
    written[p] = len(files[p]); q.w32(q.r(3), q.r(2)); return 0
def f_read(q):
    d = files[state['path']][state['pos']:state['pos'] + q.r(2)]; state['pos'] += len(d)
    q.u.mem_write(q.r(1), d); q.w32(q.r(3), len(d)); return 0
e.stub('f_open', f_open); e.stub('f_write', f_write); e.stub('f_read', f_read)
for name, z in (('OSL_ScanShort', 5), ('OSL_ScanLoad', 50), ('OSL_ScanOpen', 500)):
    state['z'] = z; e.call(name, (0,), tmo=600, quiet=True)
e.call('OSL_Calculate', tmo=600, quiet=True)

def f32(v): return struct.unpack('<I', struct.pack('<f', v))[0]
def rf(r): return struct.unpack('<f', struct.pack('<I', e.u.reg_read(r)))[0]
def correct(f, zm):
    e.u.reg_write(UC_ARM_REG_S0, f32(zm.real)); e.u.reg_write(UC_ARM_REG_S1, f32(zm.imag))
    e.call('OSL_CorrectZ', (f,), quiet=True)
    return complex(rf(UC_ARM_REG_S0), rf(UC_ARM_REG_S1))

for f in (100000, 150000, 14000000, 14050000, 149950000, 150000000, 150100000,
          150400000, 300150000, 449900000, 450000000):
    for zt in (100 + 0j, 25 + 40j, 12 - 30j):
        zc = correct(f, measured(f, zt))
        err = abs(zc - zt) / abs(zt)
        check('f=%9.3f MHz Z=%s' % (f / 1e6, zt), err < 0.005,
              'got %6.2f%+7.2fj err %.3f%%' % (zc.real, zc.imag, err * 100))
check('calibration saved, no warning', not warns and any(k.endswith('A.osl') for k in written), '%s %s' % (written, warns))
path = next(k for k in written if k.endswith('A.osl'))
saved = files[path]
HDR = 36
ES = struct.unpack("<I", saved[32:36])[0]        # bytes per point
FULL = 5833 * ES                             # whole table up to 1450 MHz, as X.osl was saved until 2026-12-24
N = (len(saved) - HDR) // ES
hdr = struct.unpack('<IHHIIIIIII', saved[:HDR])
check('header: KCAL v2 OSL, band, grid, points', hdr == (0x4C41434B, 2, 1, 100000, FMAX, 150000000, 100000, 300000, N, ES), str(hdr))

def load(data):
    files[path] = data; warns.clear(); texts.clear()
    e.call('OSL_Select', (0,), quiet=True)
    e.call('OSL_IsSelectedValid', quiet=True)
    return e.u.reg_read(UC_ARM_REG_R0)
texts = []
e.stub('WARNING', lambda q: warns.append(q.cstr(q.r(0))) or texts.append(q.cstr(q.r(1))) or 0)
body = saved[HDR:]
check('saved file (%d B) loads back' % len(saved), load(saved) == 1 and not warns, str(warns))
z = correct(14000000, measured(14000000, 25 + 40j))
check('loaded data corrects as before', abs(z - (25 + 40j)) < 0.2, str(z))
check('old format, same size: used, advice once', load(body) == 1 and warns == ['Old calibration files'], str(texts))
check('old format again: no new message', load(body) == 1 and not warns, str(warns))
check('old full-table file (%d B) loads' % FULL, load(body + bytes(FULL - len(body))) == 1, str(warns))
z = correct(14000000, measured(14000000, 25 + 40j))
check('old-format data corrects as before', abs(z - (25 + 40j)) < 0.2, str(z))
# made with another Band FMIN (other points): not used, message shows both settings
other = struct.pack('<IHHIIIIIII', 0x4C41434B, 2, 1, 200000, 1300000000, 150000000, 100000, 300000, N, ES) + body
check('other FMIN: not loaded', load(other) == 0)
check('other FMIN: message now vs file', warns == ['Calibration does not match'] and 'Now: 100 kHz - 450 MHz' in texts[0]
      and 'OSL A.osl: 200 kHz - 1300 MHz' in texts[0] and 'Calibrate again: OSL' in texts[0], repr(texts))
print(texts[0] if texts else '')
check('other FMIN again: no new message', load(other) == 0 and not warns, str(warns))
# made with a higher Band FMAX: same points first, used
big = struct.pack('<IHHIIIIIII', 0x4C41434B, 2, 1, 100000, 600000000, 150000000, 100000, 300000, N + 500, ES) + body + bytes(500 * ES)
check('higher FMAX at calibration: used', load(big) == 1 and not warns, str(texts))
check('old format, other size: not loaded', load(bytes(1000)) == 0 and warns == ['Calibration does not match'], str(texts))
# HW + OSL at startup: one message
files[path] = other; files[path.replace('A.osl', 'errcorr.osl')] = bytes(1000)
e.call('OSL_ReportDefer', (1,), quiet=True)
warns.clear(); texts.clear()
e.call('OSL_Select', (0,), quiet=True); e.call('OSL_LoadErrCorr', quiet=True)
check('startup: nothing shown before the end', not warns, str(warns))
e.call('OSL_ReportDefer', (0,), quiet=True)
check('startup: one message for HW + OSL', len(warns) == 1 and 'Calibrate again: HW + OSL' in texts[0], repr(texts))
print(texts[0] if texts else '')
e.shot = None
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
