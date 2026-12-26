# Sweep: MENU / LOG / TYPE / graph taps during a scan act at once without aborting it;
# a short tap during FAST acts (MENU, SNAP, graph) instead of only restarting the scan;
# a tap on the graph (diagram type) keeps FAST running; SNAP pauses FAST and resumes it.
# Snapshot file name keyboard opened from the sweep (Save_Snap holds a frame so the date stamp is
# never shown): the keyboard must suspend that frame, else every typed character showed one key
# late on the hardware (the emulator shows the back buffer, so the frame lock is checked directly).
exec(open('t21.py').read().split("sc=[")[0])
entry, inkb, atpop = [], [], []
st = {'kb': 0}
def kb(q):
    entry.append(q.r32(q.sym['s_frameLock'])); st['kb'] = 1; return 'real'
def hit(q):
    if st['kb']: inkb.append(q.r32(q.sym['s_frameLock']))
    return 'real'
def pop(q):
    if st['kb']: atpop.append(q.r32(q.sym['s_frameLock'])); st['kb'] = 0
    return 'real'
e.stub('KeyboardWindow', kb); e.stub('UI_HitTest', hit); e.stub('LCD_Pop', pop)
e.stub('f_opendir', 0); e.stub('f_readdir', lambda q: q.u.mem_write(q.r(1), bytes(32)) or 0)
X = lambda i: i * 80 + 38; Y = 254
KX = lambda c: 12 + c * 46; KY = lambda r: 96 + r * 44
mode = {}
af = lambda q: q.r32(q.sym['autofast'])
e.stub('WARNING', 0); e.stub('WARNINGF', 0)
sc = [('idle', 5), ('tap', 10, 70), ('idle', 400), ('do', lambda q: mode.__setitem__('start', af(q))),
      ('tap', 230, 120, 2), ('do', lambda q: mode.__setitem__('scan on after graph tap', q.r32(q.sym['scanning']))), ('idle', 60), ('do', lambda q: mode.__setitem__('after graph tap', af(q))),
      ('tap', X(1), Y, 2), ('do', lambda q: mode.__setitem__('scan on after MENU', q.r32(q.sym['scanning']))), ('idle', 40), ('tap', X(4), Y, 2), ('idle', 40),   # short taps during FAST: over before the loop polls again (the tap that aborts the scan must still act)
      ('tap', KX(0) + 21, KY(1) + 20), ('idle', 20), ('do', lambda q: mode.__setitem__('during SNAP', af(q))),
      ('tap', 450, 22), ('idle', 200), ('do', lambda q: mode.__setitem__('after SNAP', af(q))), ('tap', X(0), Y), ('idle', 20)]
e.call('PANVSWR2_Proc', (), sc, tmo=900, quiet=True)
ok = []
def check(name, good, info=''):
    ok.append(bool(good)); print('%-52s %-20s %s' % (name, info, 'OK' if good else 'FAIL'))
check('SNAP opens the keyboard inside a frame (caller)', entry == [1], str(entry))
check('no frame while the keyboard runs (keys show at once)', inkb and set(inkb) == {0}, str(sorted(set(inkb))))
check('caller frame back before the screen is restored', atpop == [1], str(atpop))
check('tap on the graph keeps FAST running', mode.get('start') == 1 and mode.get('after graph tap') == 1, str(mode))
check('MENU and graph taps do not abort the scan', mode.get('scan on after MENU') == 1 and mode.get('scan on after graph tap') == 1, '')
check('SNAP pauses FAST, then resumes it', mode.get('during SNAP') == 0 and mode.get('after SNAP') == 1, '')
print('RESULT', 'OK' if all(ok) else 'FAIL', '%d/%d' % (sum(ok), len(ok)))
