# Main screen: build date next to the version always; the orange clock only with an RTC or after
# Date/Time was set on the device (s_clockSet, until the reset).
# Snapshots window: file list with and without date (NoDate), page label, title
from emu import *
e = Emu(); e.init(0); e.shots = []
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
names = ['%08d.png' % i for i in range(1, 16)]; st = {'n': 0}
def od(q): st['n'] = 0; return 0
def rd(q):
    p = q.r(1); n = st['n']; st['n'] += 1
    q.u.mem_write(p, b'\0' * 64)
    if n < len(names):
        q.u.mem_write(p, struct.pack('<IHHB', 391734, 0x5D91, 0x6000, 0x20)); q.u.mem_write(p + 9, names[n].encode() + b'\0')
    return 0
e.stub('f_opendir', od); e.stub('f_readdir', rd); e.stub('f_closedir', 0); e.stub('f_mkdir', 0)
dates = {0: 0, 1: 0}; cur = {'nd': 0}
def fw(q):
    if q.r(3) in (150, 240): dates[cur['nd']] += 1
    return 'real'
e.stub('FONT_Write', fw)
for nd in (0, 1):
    cur['nd'] = nd
    e.u.mem_write(e.sym['NoDate'], bytes([nd]))
    # stack garbage where the date text goes
    e.call('Reload_Proc', (), [('idle', 40), ('shot', 'NoDate=%d' % nd), ('tap', 160, 250), ('idle', 30), ('shot', 'NoDate=%d NEXT' % nd), ('tap', 40, 250), ('idle', 20)], tmo=120, quiet=True)
bd = []
def fw2(q):
    if q.r(3) == 220: bd.append(1)  # the date position (x 220, y 257)
    return 'real'
e.u.mem_write(e.sym['NoDate'], bytes([1])); e.u.mem_write(e.sym['RTCpresent'], bytes(4))
e.stub('FONT_Write', fw2)
e.call('MainWnd', (), [('idle', 300), ('shot', 'main, no RTC, NoDate')], tmo=120, quiet=True)
nclock = len(bd); bd.clear()
e.u.mem_write(e.sym['s_clockSet'], b'\1')
e.call('MainWnd', (), [('idle', 300), ('shot', 'main, clock set on the device')], tmo=120, quiet=True)
nset = len(bd)
e.sheet('o/t64.png', 2)
ok = [dates[0] > 0, dates[1] == 0, nclock == 0, nset > 0]
print('orange clock texts: no RTC %d (want 0), set on the device %d' % (nclock, nset))
print('date/time texts with date: %d, NoDate: %d (nothing: the buffer was garbage)' % (dates[0], dates[1]))
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
