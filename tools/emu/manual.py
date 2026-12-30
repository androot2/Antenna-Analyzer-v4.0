# Screenshots for MANUAL.md -> screens/manual/*.png
#   python manual.py            all groups, 6 processes (about a minute)
#   python manual.py sweep tdr  only these groups
# The firmware draws the screens; the loads (antenna, cable, filter, coil, quartz) are models below.
# Groups named after a test (t59 ...) run that test and keep some of its shots.
import os, re, sys, cmath, math, runpy, struct, subprocess, zlib
from emu import *
T = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(T, '..', '..', 'screens', 'manual')
H_ = open(os.path.join(T, '..', '..', 'Src', 'analyzer', 'config', 'config.h')).read()
body = H_[H_.index('typedef enum'):]
names = re.findall(r'^\s*(CFG_PARAM_\w+)', body[:body.index('CFG_NUM_PARAMS')], re.M)
P = lambda n: names.index('CFG_PARAM_' + n)

def save(name, rgb, portrait=False):
    if portrait:                               # Tetris: the screen is turned
        o = bytearray()
        for y in range(480):
            for x in range(272):
                q = ((271 - x) * 480 + y) * 3; o += rgb[q:q + 3]
        png(os.path.join(OUT, name + '.png'), 272, 480, bytes(o))
    else:
        png(os.path.join(OUT, name + '.png'), W, H, rgb)
    print(name, flush=True)

def flush(e):
    for n, d in e.shots:
        save(n, d)
    e.shots = []

# ---- load models: impedance at f (Hz) -----------------------------------------------------------
def line(zl, f, m, vf=0.66, z0=50.0, db100=4.9):
    a = db100 / 8.686 * math.sqrt(f / 1e7) / 100 * m          # loss, Np (RG58: 4.9 dB / 100 m at 10 MHz)
    g = complex(a, 2 * math.pi * f / (299792458 * vf) * m)
    t = cmath.tanh(g)
    return z0 * (zl + z0 * t) / (z0 + zl * t)
def dipole(f, f0=14.15e6, r=62.0, q=11.0):
    return complex(r * (f / f0) ** 2, r * q * (f / f0 - f0 / f))
antenna = lambda f: line(dipole(f), f, 8)                      # 20 m dipole on 8 m of coax
def cable(f):                                                  # 12 m 50 Ohm + 6 m 75 Ohm, open end
    return line(line(1e5, f, 6, 0.82, 75.0), f, 12, 0.82)
def bandpass(f, f0=14.2e6, bw=1.1e6):                          # S21 of a filter, dB (<= 0)
    x = 2 * (f - f0) / bw
    return max(-58.0, -1.4 - 10 * math.log10(1 + x ** 6))

def new(z=antenna, day=0):
    e = Emu(); e.init(day); e.shots = []; st = e.st = {'f': 14e6, 'z': z}
    def meas(q):
        if q.r(0): st['f'] = q.r(0)
        q.tick += 5; return 0
    for n in ('DSP_Measure', 'DSP_MeasureLC'): e.stub(n, meas)
    e.stub('DSP_MeasuredZ', lambda q: complex(st['z'](st['f'])))
    e.stub('GEN_GetLastFreq', lambda q: int(st['f']))
    e.stub('DSP_MeasuredMagVmv', 120.0); e.stub('DSP_MeasuredMagImv', 95.0)
    e.stub('DSP_MeasuredDiffdB', 2.0); e.stub('DSP_MeasuredPhaseDeg', 4.0)
    e.stub('OSL_IsErrCorrLoaded', 1); e.stub('OSL_IsSelectedValid', 1); e.stub('OSL_IsLCCorrLoaded', 1)
    e.stub('OSL_CorrectZ', lambda q: complex(0, 0))
    for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
    e.stub('UB_ADC3_SINGLE_Read_MW', lambda q: 2430)
    e.var('Volt_max_Display', 4200, '<i'); e.var('VoltFloat', 3.96, '<f'); e.var('percent', 78.0, '<f')
    e.cfg = lambda n, v: e.call('CFG_SetParam', (P(n), v), quiet=True)
    e.cfg('OSL_SELECTED', 0); e.cfg('BAND_FMAX', 1300000000); e.cfg('SI5351_MAX_FREQ', 270000000)
    return e
tap = lambda x, y, wait=30: [('tap', x, y), ('idle', wait)]
S = lambda n: [('shot', n)]

# ---- groups -------------------------------------------------------------------------------------
def settings():
    e = new()
    SET = tap(425, 225, 150)
    sc = [('idle', 200)] + S('main_menu') + [('press', x, 100) for x in range(400, 99, -10)] + [('idle', 60)] + S('main_menu2') + SET + S('settings')
    sc += tap(80, 80, 60) + S('colours') + tap(40, 22, 60)
    sc += tap(80, 155, 60) + S('battery') + tap(40, 22, 60)
    sc += tap(400, 80, 60) + S('calibration_menu') + tap(40, 22, 60)
    sc += tap(240, 155, 60) + S('date') + tap(40, 22, 60)
    sc += tap(240, 80, 60) + S('config_groups') + tap(80, 80, 60) + S('config_item')
    e.call('MainWnd', (), sc, tmo=100); flush(e)
    e.var('s_page', 0); e.call('MainWnd', (), [('idle', 100)] + S('main_menu3'), tmo=60); flush(e)

def sweep():
    e = new(); e.cfg('PAN_F1', 13500000); e.cfg('PAN_SPAN', 1000); e.cfg('LOGLOG', 0)
    TYPE = tap(278, 255)
    sc = [('idle', 500)] + S('sweep_swr') + tap(200, 255) + S('sweep_log2') + tap(200, 255) + TYPE + S('sweep_swr_z')
    sc += TYPE + S('sweep_swr_rx') + TYPE + S('sweep_rx') + TYPE + S('sweep_s11') + TYPE + S('sweep_smith') + TYPE
    sc += tap(120, 255) + S('sweep_menu2') + tap(25, 255, 10)
    e.call('PANVSWR2_Proc', (), sc, tmo=100); flush(e)
    e.u.mem_write(0x2004F800, struct.pack('<II', 14000, 9))
    e.call('PanFreqWindow', (0x2004F800, 0x2004F804, 1), [('idle', 6)] + S('frequency_window')); flush(e)
    e.call('PanFreqWindow', (0x2004F800, 0, 0), [('idle', 6)] + S('frequency_only')); flush(e)
    e.u.mem_write(0x2004F900, b'00000012\0' + b'\0' * 30); e.u.mem_write(0x2004FA00, b'Enter the file name\0')
    e.call('KeyboardWindow', (0x2004F900, 8, 0x2004FA00), [('idle', 6)] + S('keyboard')); flush(e)

def daylight():
    e = new(day=1); e.cfg('PAN_F1', 13500000); e.cfg('PAN_SPAN', 1000)
    e.call('PANVSWR2_Proc', (), [('idle', 500)] + S('sweep_daylight') + tap(25, 255, 10), tmo=100); flush(e)

def single():
    e = new(); e.cfg('MEAS_F', 14300000)
    sc = [('idle', 420)] + S('single_freq') + tap(330, 75, 420) + S('single_lcmatch') + tap(330, 75, 5) + tap(100, 110, 420) + S('single_parallel')
    e.call('Single_Frequency_Proc', (), sc, tmo=100); flush(e)
    e.call('Tune_SWR_Proc', (), [('idle', 80)] + tap(336, 250, 40) + S('tune_swr'), tmo=100); flush(e)

def multi():
    F0 = [3.65e6, 7.1e6, 14.15e6, 21.2e6, 28.5e6]
    e = new(lambda f: dipole(f, min(F0, key=lambda a: abs(a - f)) * 1.004, 55.0 + 8 * (f > 2e7), 9 + 4 * (f < 5e6)))
    for i, (f, b) in enumerate(((3650, 200), (7100, 200), (14150, 400), (21200, 1000), (28500, 2000))):
        e.cfg('MULTI_F%d' % (i + 1), f); e.cfg('MULTI_BW%d' % (i + 1), b)
    e.call('MultiSWR_Proc', (), [('idle', 420)] + S('multi_swr'), tmo=100); flush(e)

def s21():
    e = new()
    e.cfg('S21_F1', 11200000); e.cfg('S21_SPAN', 10000); e.cfg('PAN_CENTER_F', 0)
    e.stub('OSL_IsTXCorrLoaded', 1)
    e.w32(e.sym['WORK_Ptr'], e.sym['WORK_BUFF'])
    e.stub('CalcBin107', lambda q: -bandpass(q.r(0)))
    e.stub('DSP_MeasureTrack', 0)
    e.call('Track_Proc', (), tap(90, 180, 10) + tap(120, 255, 60) + tap(168, 222, 30) + S('s21'), tmo=100); flush(e)

def tdr():
    e = new(cable); e.cfg('TDR_VF', 82); e.cfg('PAN_NSCANS', 1)
    e.call('TDR_Proc', (), [('idle', 6)] + tap(370, 20, 700) + S('tdr') + tap(140, 255, 20) + S('tdr_vf'), tmo=100); flush(e)

def misc():
    e = new(); e.cfg('GEN_F', 14200000)
    e.call('GENERATOR_Window_Proc', (), [('idle', 130)] + S('rf_gen'), tmo=60); flush(e)
    e.stub('f_stat', 4)
    def kv(name, txt): e.u.mem_write(e.sym[name], txt.encode() + b'\0')
    ws = e.sym['g_ws_data']
    for off, t in ((0, 'N0CALL'), (12, 'KO00'), (23, '10')): e.u.mem_write(ws + off, t.encode() + b'\0')
    e.call('WeakSignal_Proc', (), [('idle', 20)] + S('wspr'), tmo=60); flush(e)
    e.stub('USBD_Proc', lambda q: 'real')
    if 'USBD_Proc' in e.sym: e.call('USBD_Proc', (), [('idle', 6)] + S('usb'), tmo=60); flush(e)
    e.call('CUBE_Proc', (), [('idle', 25)] + S('cube'), tmo=60); flush(e)

# shot of a test -> file name
TESTS = {
    't1': {'osl': 'cal_osl', 's21': 'cal_s21', 'hw': 'cal_hw'},
    't53': {'Short at 50 %': 'cal_osl_running'},
    't54': {'result, new limits': 'oscillator_test'},
    't56': {'scan 2: -6 dB, previous dim': 'signal_level'},
    't58': {'AUTO, 2 uH': 'lc_meter', 'C mode, CONFIG panel open': 'lc_config'},
    't59': {'results': 'quartz', 'graph': 'quartz_graph'},
    't64': {'NoDate=0': 'snapshots'},
    't11': {'Spectrum': 'find_spectrum', 'One band': 'find_result'},
    't7': {'cursor 2500': 'dsp'},
    't70': {'sweep_compare': 'sweep_compare'},
    't71': {'sdr_rx': 'sdr_rx'}, 't71 FM': {'FM': 'sdr_fm'},
    **{'t72 ' + n: {'p2_' + n: 'p2_' + n} for n in ('report dipole feed unun log loss z0 vf cut match filter amp coil core xtal level freq harm gen').split()},
    **{'t75 ' + n: {'p3_' + n.split()[0]: 'p3_' + n.split()[0]} for n in ('agen,sstvtx m2,cw,rttytx,train,rtty,psk,aprs,dtmf,scope,ncdxf,noise,pattern,ab,info,trap,ferrite,att,self').split(',')},
    't75 calc': {'p3_calc': 'p3_calc', 'p3_calc0': 'p3_calc_antenna', 'p3_calc4': 'p3_calc_filter', 'p3_calc7': 'p3_calc_loop'},
    't72 entry': {'entry': 'number_entry'},
    't5': {'30 wpm': 'morse'},
    't6': {'after 14 drops': 'tetris'},
}
def from_test(t):
    def keep(s, *a, **k):
        for n, d in s.shots:
            if n in TESTS[t]: save(TESTS[t][n], d)
        s.shots = []
    Emu.sheet = keep
    sys.argv = t.split()                       # test and its argument
    if t == 't6':                              # draws its own (portrait) sheet
        import builtins
        src = open(os.path.join(T, 't6.py')).read().split('# portrait sheet')[0]
        g = {'__name__': 't6'}; exec(src, g)
        save('tetris', dict(g['e'].shots)['after 14 drops'], True)
    else:
        runpy.run_path(os.path.join(T, sys.argv[0] + '.py'), run_name='shots')

GROUPS = {f.__name__: f for f in (settings, sweep, daylight, single, multi, s21, tdr, misc)}
if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    os.chdir(T)
    if len(sys.argv) > 1:
        for g in sys.argv[1:]:
            GROUPS[g]() if g in GROUPS else from_test(g)
    else:
        from concurrent.futures import ThreadPoolExecutor
        run = lambda g: (g, subprocess.run([sys.executable, __file__, g], capture_output=True, text=True))
        with ThreadPoolExecutor(6) as ex:
            for g, r in ex.map(run, list(GROUPS) + list(TESTS)):
                print(g, 'OK' if r.returncode == 0 else 'FAIL\n' + r.stdout[-600:] + r.stderr[-900:], flush=True)
