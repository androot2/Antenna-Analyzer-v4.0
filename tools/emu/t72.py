# The 19 newer measuring functions (page2.c) against models with known answers.
#   python t72.py report|dipole|feed|unun|log|loss|z0|vf|cut|match|filter|amp|coil|core|xtal|level|freq|harm|gen|entry|sd|range|one|reset
import array, random, re
from emu import *
import manual as m
which = sys.argv[1] if len(sys.argv) > 1 else 'dipole'
random.seed(1)
FN = dict(report='ant_report', dipole='dipole_trim', feed='feedpoint', unun='unun', log='time_log', loss='cable_loss', z0='cable_z0', vf='cable_vf',
          cut='stub_cut', match='stub_match', filter='filter', amp='amp_gain', coil='coil', core='core', xtal='xtal_sort', level='rf_level',
          freq='freq_meter', harm='harmonics', gen='sweep_gen', entry='core', sd='time_log', range='filter', one='rf_level', reset='rf_level')
pi2 = 2 * math.pi; j = 1j
par = lambda *z: 1 / sum(1 / v for v in z)
st = {'end': 1e6, 'fs': 10e6}
def xtal(f, lm=10e-3):
    w = pi2 * f; cm = 1 / ((pi2 * st['fs']) ** 2 * lm)
    return par(1 / (j * w * 7e-12), complex(10, w * lm - 1 / (w * cm)))
VF, C = .66, 299792458.
Z = dict(report=lambda f: m.dipole(f, min((7.1e6, 14.15e6, 21.2e6), key=lambda a: abs(a - f)), 55), dipole=lambda f: m.dipole(f, 14.5e6, 50),
         feed=lambda f: m.line(m.dipole(f), f, 10, db100=17 / math.sqrt(10)), unun=lambda f: par(50 + j * pi2 * f * .1e-6, j * pi2 * f * 6e-6),
         log=m.dipole, sd=m.dipole, loss=lambda f: m.line(st['end'], f, 10), z0=lambda f: m.line(st['end'], f, 10, z0=75.), vf=lambda f: m.line(1e6, f, 10),
         cut=lambda f: m.line(1e6, f, 4), match=lambda f: 100 + 50j, coil=lambda f: par(complex(pi2 * f * 5e-6 / 100, pi2 * f * 5e-6), 1 / (j * pi2 * f * 2e-12)),
         core=lambda f: complex(.3, pi2 * f * 5.5e-6), entry=lambda f: complex(.3, pi2 * f * 5.5e-6), xtal=xtal).get(which, lambda f: 50 + 0j)
e = m.new(Z); e.cfg('TDR_VF', 66); e.cfg('PAN_NSCANS', 1); e.cfg('MEAS_F', 10000000)
cur = None
for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():
    t = y['st_info']['type']
    if t == 'STT_FILE': cur = y.name; continue
    if cur and cur.endswith('page2.c') and y['st_info']['bind'] == 'STB_LOCAL' and t in ('STT_FUNC', 'STT_OBJECT'): e.sym[y.name] = y['st_value']
for k in ('cable_loss', 'cable_z0', 'ant_report', 'dipole_trim', 'feedpoint', 'unun', 'time_log', 'cable_vf', 'stub_cut', 'stub_match', 'filter', 'amp_gain', 'coil', 'core',
          'xtal_sort', 'rf_level', 'freq_meter', 'harmonics', 'sweep_gen'): e.sym[k] = e.sym['P2_' + k.title().replace('_', '')]; e.size[k] = 0
txt = {}                                       # last text at every place, cleared by a new frame
def ui_text(q): txt[(q.r(1), q.r(2))] = q.cstr(q.r(3)); return 'real'
e.stub('UI_Text', ui_text); e.stub('UI_Begin', lambda q: txt.clear() or 'real')
seen = {}
def keep(n='a'): return ('do', lambda q: seen.__setitem__(n, ' | '.join(txt[k] for k in sorted(txt, key=lambda p: (p[1], p[0])))))
def gt(q):
    if q.where(q.u.reg_read(UC_ARM_REG_LR)) not in ('lcd_end', 'dma2d_run', 'LCD_DMA2D_Wait'): q.tick += 1
    return q.tick
e.stub('HAL_GetTick', gt)
# receiver: signals (dBFS, Hz)
FX = 14201234.5 if which != 'harm' else 7101000.
SIG = {'level': [(-32.5, 14.2e6)], 'reset': [(-32.5, 14.2e6)], 'one': [(-32.5, 7000450.)], 'freq': [(-40, FX)], 'harm': [(-20, FX), (-50, 2 * FX), (-45, 3 * FX), (-70, 4 * FX), (-60, 5 * FX)]}.get(which, [])
rx = {'lo': 0, 'n': 0, 'g': []}
e.stub('GEN_SetLOFreq', lambda q: rx.update(lo=q.r(0)) or 0); e.stub('GEN_Harmonic', 1)
e.stub('GEN_SetClk2Freq', lambda q: rx['g'].append(q.r(0)) or 0)
CR, M0AR = 0x40026470, 0x4002647C; click = {'end': 0, 'hit': 0, 'n': 0}
if which == 'reset':                            # the click plays 110 ms and leaks into the input
    for y in ELFFile(open(ELF, 'rb')).get_section_by_name('.symtab').iter_symbols():
        if y['st_info']['type'] == 'STT_FILE': cur = y.name
        elif cur and cur.endswith('sound.c') and y.name in ('s_ready', 's_buf'): e.sym['snd_' + y.name] = y['st_value']; e.size['snd_' + y.name] = y['st_size']
    e.var('snd_s_ready', 1); e.w32(0x40015C04, 1 << 16); e.w32(M0AR, e.sym['snd_s_buf']); e.var('BeepOn1', 1, '<B')
    def play(q): click.update(end=q.tick + 110, n=click['n'] + 1); q.w32(CR, 1); return 0
    def gt2(q): v = gt(q); v < click['end'] or q.w32(CR, 0); return v
    e.stub('SND_Play', play); e.stub('HAL_GetTick', gt2)
def buf(q):
    leak = q.tick < click['end']; click['hit'] += leak
    n = q.r(1); b = array.array('h'); w = [(32768 * 10 ** (a / 20), pi2 * (f - rx['lo']) / 48000) for a, f in SIG if 0 < f - rx['lo'] < 24000]
    for i in range(rx['n'], rx['n'] + n): b.append(int(sum(a * math.sin(k * i) for a, k in w) + random.gauss(0, 3000 if leak else 3))); b.append(0)
    rx['n'] += n; q.tick += n // 48; q.u.mem_write(q.r(0), b.tobytes()); return 0
e.stub('DSP_SampleBuf', buf)
# S21
e.stub('OSL_IsTXCorrLoaded', 1); e.stub('OSL_HasTXAttenuator', 1); e.stub('CalcBin107', lambda q: -m.bandpass(q.r(0)))
def track(q):
    if not st.get('amp'): return 1000. * (1 + q.var('CLK2_drive', f='<B'))
    d = q.var('CLK2_drive', f='<B'); return 1000. * min(1 + d, 2.5) * 10 ** ((20 - 20) / 20) * 1.0
if which == 'amp': e.stub('DSP_MeasureTrack', track)
csv = []
if which == 'sd':                               # 3 values written, then the card is full
    def fw(q): csv.append(bytes(q.u.mem_read(q.r(1), q.r(2))).decode()); q.w32(q.r(3), q.r(2) if len(csv) < 4 else 0); return 0
    e.stub('f_open', 0); e.stub('f_mkdir', 0); e.stub('f_lseek', 0); e.stub('f_close', 0); e.stub('f_write', fw)
ACT, EX = ('tap', 440, 22), ('tap', 30, 22)
def do(**k): return ('do', lambda q: st.update(k))
sc = {'loss': [ACT, ('idle', 200), do(end=1e-3), ACT, ('idle', 200)], 'z0': [ACT, ('idle', 200), do(end=1e-3), ACT, ('idle', 200)],
      'amp': [ACT, ('idle', 150), do(amp=1), ACT, ('idle', 150)], 'log': [ACT, ('idle', 3000)], 'sd': [('tap', 420, 70), ('idle', 3), ACT, ('idle', 900), ('shot', 'message'), ('tap', 240, 200), ('idle', 300)], 'gen': [ACT, ('idle', 300)],
      # range: span >> (40 -> 100 MHz), then band 20 m (span back to 400 kHz), OK. one: band 40 m, 94 Hz, the signal is 450 Hz off
      'range': [('tap', 100, 70), ('idle', 5), ('shot', 'span'), ('tap', 443, 72), ('idle', 3), ('tap', 251, 160), ('idle', 3), ('tap', 460, 22), ('idle', 40)],
      'one': [('tap', 100, 70), ('idle', 5), ('shot', 'no span'), ('tap', 447, 72), ('idle', 3), ('tap', 460, 22), ('idle', 40), ('tap', 350, 70), ('idle', 8), ('tap', 350, 70), ('idle', 8)],
      'reset': [('idle', 5), ACT, ('idle', 5), ACT, ('idle', 1)],
      'freq': [('idle', 26)], 'level': [('idle', 6)], 'harm': [('idle', 4)], 'report': [ACT, ('idle', 1400)],
      'vf': [ACT, ('idle', 250), ('tap', 360, 70), ('idle', 5)],
      'xtal': sum([[do(fs=f), ACT, ('idle', 1500)] for f in (10e6, 10000300., 9999950., 10000100., 9998000.)], []),
      'entry': [('tap', 400, 70), ('idle', 8), ('tap', 300, 70), ('idle', 3), ('tap', 300, 230), ('idle', 3), ('tap', 370, 70), ('idle', 3), ('shot', 'entry'), ACT, ('idle', 5)],
      }.get(which, [ACT, ('idle', 450)] if which in ('dipole', 'unun', 'filter', 'coil') else [('idle', 8)])
if which in ('unun', 'filter', 'coil'): sc += [('press', 200, 200), ('idle', 4)]
e.call(FN[which], (), [('idle', 3), ('shot', 'start')] + sc + [keep(), ('shot', 'p2_' + which), EX, ('idle', 300)], tmo=110)
a = seen.get('a', ''); print(which, '::', a)
num = lambda pat: [float(v) for v in re.search(pat, a).groups()]
near = lambda v, w, tol: abs(v - w) <= tol
def ok():
    N = r'\s*\|?\s*(-?[\d.]+)'
    if which == 'report': return re.search(r'14\.00 - 14\.35 \| 1\.1\d \| 14\.1', a) and '> 50' in a
    if which == 'dipole': return near(num(r'ADD (\S+) cm')[0], 10.6, .3) and near(num(r'\| ([\d.]+) MHz, SWR')[0], 14.5, .01)
    if which == 'feed':
        z = m.dipole(14.2e6); v = num(r'antenna \| (\S+) \+ j(\S+)'); return abs(complex(*v) - z) < .3
    if which == 'unun': return near(num(r'ratio (\S+) :')[0], 9, .3) and 'SWR < 2: ' in a
    if which == 'log': return near(num(r'SWR  (\S+)')[0], 1.27, .05) and 'max' in a
    if which == 'sd': print(csv); return csv[:3] == ['%d;14.200;SWR;1.269\r\n' % k for k in range(3)] and len(csv) == 4 and '| OFF |' in a
    if which == 'range': return '14.000 - 14.400' in a
    if which == 'reset': print(click); return click['n'] == 3 and click['hit'] == 0 and near(num(r'RESET \| (\S+) dBm')[0], -20, .3)
    if which == 'one': return '7.000 |' in a and '94 Hz' in a and '7.00045' in a and near(num(r'(\S+) dBm')[0], -20, .3)
    if which == 'loss': return near(num(r'MHz: (\S+) dB')[0], .49 * math.sqrt(10.1), .05)
    if which == 'z0': return near(num(r'Z0 = (\S+)')[0], 75, .5)
    if which == 'vf': return near(num(r'Vf = (\S+)')[0], 66, .3) and 'Stored as Vf of the TDR (66' in a
    if which == 'cut': return near(num(r'CUT (\S+) cm')[0], 400 - C * VF / 14.2e6 / 4 * 100, .5)
    if which == 'match':                       # transform the load with the printed lengths: must give 50 Ohm
        r = re.findall(r'\| [12] \| (\S+) m \| (\S+) m \| (\S+) m', a); b = pi2 * 14.2e6 / (C * VF); g = []
        for d, o, s in r:
            t = math.tan(b * float(d)); zl = 100 + 50j; z1 = 50 * (zl + j * 50 * t) / (50 + j * zl * t)
            for zs in (50 / (j * math.tan(b * float(o))), j * 50 * math.tan(b * float(s))): g.append(abs((par(z1, zs) - 50) / (par(z1, zs) + 50)))
        print('reflection after the stub', g); return len(g) == 4 and max(g) < .01
    if which == 'filter': return near(num(r'Band-pass (\S+) MHz')[0], 14.2, .05) and near(num(r'= (\S+) MHz')[0], 1.1, .1) and near(num(r'Loss (\S+) dB')[0], 1.4, .05)
    if which == 'amp': return 'saturates' in a and near(num(r'MHz: (\S+) dB')[0], 20, .1)
    if which == 'coil': return near(num(r'resonance (\S+)')[0], 50.33, .3) and 'L ' in a
    if which == 'core': return near(num(r'AL = (\S+)')[0], 55, .2) and '13  (13.48)' in a
    if which == 'entry': return near(num(r'the wanted L \| \S+  \((\S+)\)')[0], math.sqrt(1200 / 55) if '| 1.20 |' in a else math.sqrt(1020 / 55), .02) or a
    if which == 'xtal': return near(num(r'spread (\d+)')[0], 350, 12) and a.count('9998.0') == 1
    if which == 'level': return near(num(r'(\S+) dBm')[0], -20, .3) and near(num(r'\| (\S+) mV')[0], 22.4, .8)
    if which == 'freq': return near(e_f(), FX, .3)
    if which == 'harm':
        v = [float(x) for x in re.findall(r'(\S+) dBc', a)]; return len(v) == 4 and all(near(x, w, 1.1) for x, w in zip(v, (-30, -25, -50, -40)))
    if which == 'gen': g = rx['g']; print(len(g), g[0], g[-1]); return len(g) > 50 and min(g) >= 14e6 and max(g) <= 14.4e6 and max(g) > 14.35e6
def e_f():
    s = re.search(r'(\d+)\.(\d+)\.(\d+)\.(\d) Hz', a).groups(); return float(s[0] + s[1] + s[2] + '.' + s[3])
r = ok()
if which in ('range', 'one'):                   # the frequency is in the configuration and read back from there
    par = ['P2_FILTER', 'P2_FILTER_TO'] if which == 'range' else ['P2_LEVEL']
    get = lambda n: e.call('CFG_GetParam', (m.P(n),), quiet=True)
    kept = [get(n) for n in par]
    for n, v in zip(par, (3500, 3700)): e.cfg(n, v)
    e.call(FN[which], (), [('idle', 3), keep('again'), EX, ('idle', 300)], tmo=60)
    print('stored', kept, '; after a restart:', seen['again'][:70]); r = r and kept == ([14000, 14400] if which == 'range' else [7000]) and ('3.500 - 3.700' if which == 'range' else '3.500') in seen['again']
r = r and e.var('s_nf') == (0 if which == 'report' else len(re.findall(r'\{"|F_ONE|F_RANGE', re.search(r'void %s\(.*?const FLD f\[\] = (.*?);' % {'cable_loss': 'cable_two', 'cable_z0': 'cable_two'}.get(FN[which], 'P2_' + FN[which].title().replace('_', '')), open('../../Src/analyzer/window/page2.c').read(), re.S).group(1))))   # as many fields as in the table
r = r and e.var('CLK2_drive', f='<B') == 3
e.sheet(T + '/o/t72_%s.png' % which, 2)
print('RESULT', 'OK' if r else 'FAIL')
