# FREQ SWEEP, COMPARE (MENU, button 4): the memory M1 at the frequencies of the present sweep, message without a memory, off again.
from emu import *
import manual as m, cmath
m.OUT = T + '/o'
st = {'f0': 14.15e6}
model = lambda f, f0: m.dipole(f, f0, 55.0)
e = m.new(lambda f: model(f, st['f0']))
e.stub('f_open', 0); e.stub('f_write', lambda q: (q.w32(q.r(3), q.r(2)), 0)[1])
e.cfg('PAN_F1', 13500000); e.cfg('PAN_SPAN', 1000); e.cfg('LOGLOG', 0); e.cfg('S11_SHOW', 1)
R = {}
def ref(name):
    def f(q):
        z = struct.unpack('<802f', q.u.mem_read(q.sym['s_cmpZ'], 3208)); R[name] = (q.var('s_cmp'), q.var('f1'), q.var('span', f='<B'), [complex(z[2 * i], z[2 * i + 1]) for i in range(401)])
    return ('do', f)
cmpb = lambda w=60: [('tap', 278, 255), ('idle', w)]
tap = m.tap; S = m.S
sc = [('idle', 60)] + tap(120, 255, 10) + cmpb(10) + S('no memory') + [('idle', 40), ref('none')]
sc += tap(200, 255) + tap(466, 40, 100)                       # STORE, M1 (stops FAST)
sc += [('do', lambda q: st.update(f0=14.03e6)), ('idle', 20)] + cmpb(20) + tap(440, 255, 60) + S('sweep_compare') + [ref('same')]
for n in ('swr z', 'swr rx', 'compare_rx', 'compare_s11', 'compare_smith', 'swr'): sc += tap(230, 120, 12) + S(n)
sc += tap(440, 255, 10) * 2 + tap(466, 210, 60) + S('span 2 MHz') + [ref('wide')]     # STOP, Z+
sc += cmpb(40) + S('off') + [ref('off')] + tap(25, 255, 10)
e.call('PANVSWR2_Proc', (), sc, tmo=110)
def err(name, f1, khz):                                        # reference against the model, on G
    g = lambda z: (z - 50) / (z + 50); bad = 0; n = 0
    for i, z in enumerate(R[name][3]):
        f = f1 + i * khz * 1000 / 400
        inside = 13.5e6 - 1 <= f <= 14.5e6 + 1
        if inside != (z == z): bad = 9
        if z == z: n += 1; bad = max(bad, abs(g(z) - g(model(f, 14.15e6))))
    return round(bad, 4), n
a, b = err('same', 13.5e6, 1000), err('wide', 13.5e6, 2000)
print('without memory', R['none'][0], 'same span', R['same'][:3], a, 'wide', R['wide'][:3], b, 'off', R['off'][0])
ok = R['none'][0] == 0 and R['same'][0] == 1 and a[0] < 1e-3 and a[1] == 401 and R['wide'][0] == 1 and b[0] < 2e-3 and b[1] == 201 and R['off'][0] == 0
e.sheet(T + '/o/t70.png', 3)
print('RESULT', 'OK' if ok else 'FAIL')
