# Files from the SD card are untrusted (copied by USB, damaged config):
# - SHOW of a snapshot / logo: a PNG bigger than bmpFileBuffer is not read,
#   a read error closes the file (_FS_LOCK 1), small pictures are centred,
#   too big ones (pixels) give a warning;
# - CFG_Init limits Band FMIN / FMAX, which size the OSL tables.
import os, re, struct, zlib
from emu import *
H = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H[H.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)
FIL_FSIZE = 512 + 12          # offsetof(FIL, fsize), _FS_TINY 0, _MAX_SS 512
BUF = 391734                  # SCREENSHOT_FILE_SIZE

def png(w, h):
    raw = b''.join(b'\0' + bytes([200, 40, 40]) * w for _ in range(h))
    c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(raw)) + c(b'IEND', b'')

e = Emu(); e.init(0)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-44s %-40s %s' % (name, info, 'OK' if good else 'FAIL'))

st = {}
def reset(size, data=b'', rd=0, bmp_missing=False):
    st.update(size=size, data=data, rd=rd, reads=0, closes=0, warns=[], bmp_missing=bmp_missing)
def f_open(q):
    if st['bmp_missing'] and q.cstr(q.r(1)).endswith('.bmp'):
        return 4
    q.w32(q.r(0) + FIL_FSIZE, st['size']); return 0
def f_read(q):
    st['reads'] += 1
    if st['rd']:
        return st['rd']
    n = min(q.r(2), len(st['data']))
    q.u.mem_write(q.r(1), st['data'][:n]); q.w32(q.r(3), n); return 0
def f_close(q): st['closes'] += 1; return 0
e.stub('f_open', f_open); e.stub('f_read', f_read); e.stub('f_close', f_close)
e.stub('WARNING', lambda q: st['warns'].append(q.cstr(q.r(0))) or 0)

def show(shot='picture'):
    e.u.mem_write(e.sym['fileNames'], b'A.PNG\0')   # shot while it waits for a touch
    e.call('SCREENSHOT_ShowPicture', (0,), [('idle', 2), ('shot', shot), ('press', 10, 10)], tmo=300, quiet=True)

# 1. PNG bigger than the buffer: not read, closed, one warning
reset(BUF + 100000); show()
check('SHOW too big file: not read', st['reads'] == 0, 'reads %d' % st['reads'])
check('SHOW too big file: closed', st['closes'] == 1, 'closes %d' % st['closes'])
check('SHOW too big file: warning', st['warns'] == ['Picture too big'], str(st['warns']))
# 2. read error: the file is closed
reset(5000, rd=1); show()
check('SHOW read error: closed', st['closes'] == 1, 'closes %d' % st['closes'])
# 3. small picture: shown centred, no warning
d = png(100, 60); reset(len(d), d); e.shots = []; show('small png')
img = e.shots[-1][1]; px = lambda x, y: img[(y * W + x) * 3:(y * W + x) * 3 + 3]
check('SHOW 100x60: centred', px(240, 136) == bytes([200, 40, 40]) and px(5, 5) != bytes([200, 40, 40]),
      'centre %s corner %s' % (px(240, 136).hex(), px(5, 5).hex()))
check('SHOW 100x60: no warning', not st['warns'], str(st['warns']))
# 4. picture with more pixels than the screen: warning, nothing drawn past it
d = png(600, 300); reset(len(d), d); show()
check('SHOW 600x300: warning', st['warns'] == ['Picture too big'], str(st['warns']))
# 5. logo: too big file is not read
reset(BUF + 1, bmp_missing=True)
r = e.call('ShowLogo', (), [('idle', 10)], tmo=300, quiet=True)
check('logo too big: not read, -1', st['reads'] == 0 and r == 0xFFFFFFFF, 'reads %d r %x' % (st['reads'], r))

# 6. config file with band limits outside the OSL tables
A = e.sym['g_cfg_array']; N = e.size['g_cfg_array']
cfg = bytearray(e.u.mem_read(A, N))
for n, v in (('BAND_FMIN', 50000), ('BAND_FMAX', 2500000000), ('SYNTH_TYPE', 2)):
    cfg[4 * P(n):4 * P(n) + 4] = struct.pack('<I', v)
def f_stat(q): q.w32(q.r(1), N); return 0
e.stub('f_stat', f_stat)
reset(N, bytes(cfg))
e.call('CFG_Init', (), [('idle', 10)], tmo=300, quiet=True)
rd = lambda n: e.r32(A + 4 * P(n))
check('config FMIN 50 kHz -> 100 kHz', rd('BAND_FMIN') == 100000, str(rd('BAND_FMIN')))
check('config FMAX 2.5 GHz -> 2000 MHz (MAX_BAND_FREQ)', rd('BAND_FMAX') == 2000000000, str(rd('BAND_FMAX')))
for v, want in ((150000, 100000), (300000, 300000), (900000, 100000)):
    cfg[4 * P('BAND_FMIN'):4 * P('BAND_FMIN') + 4] = struct.pack('<I', v); reset(N, bytes(cfg))
    e.call('CFG_Init', (), [('idle', 10)], tmo=300, quiet=True)
    check('config FMIN %d -> %d' % (v, want), rd('BAND_FMIN') == want, str(rd('BAND_FMIN')))
e.sheet(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'o', 't52.png'), 1)
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
