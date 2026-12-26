# End-to-end test of the Ethernet screen view in the emulator:
# HAL ETH stubbed at descriptor level, a tiny TCP client in Python talks to the
# real lwIP + httpview.c, the /fb frame is decoded like the browser does.
import struct, sys
from emu import *

HTTP_ID = 113
e = Emu(); e.init(0)
ROT = int(sys.argv[1]) if len(sys.argv) > 1 else 0
e.call('LCD_Set_Orientation', (ROT,), quiet=True)
e.u.mem_map(0x1FF0F000, 0x1000); e.u.mem_write(0x1FF0F420, bytes.fromhex('3a0024000d51353339343231'))
a0 = e.sym['Sleep'] & ~1; code = bytearray(e.u.mem_read(a0, e.size['Sleep']))
for i in range(0, len(code) - 1, 2):
    if code[i:i + 2] == b'\x30\xbf': code[i:i + 2] = b'\x00\xbf'  # WFI -> NOP (no interrupts in the emulator)
e.u.mem_write(a0, bytes(code))
HE = e.sym['heth']; RXB = e.sym['s_rxBuf']; RXD = e.sym['s_rxDesc']; NETIF = e.sym['s_netif']
TXB = e.sym['s_txBuf']

CMAC = bytes.fromhex('aabbccddeeff'); CIP = bytes([192, 168, 1, 10]); DIP = bytes([192, 168, 1, 23])
rxq = []; st = {'link': 0, 'dhcp': 0, 'tx': 0, 'frames': 0}

def csum(b):
    if len(b) % 2: b += b'\0'
    s = sum(struct.unpack('!%dH' % (len(b) // 2), b)); s = (s >> 16) + (s & 0xffff); s += s >> 16
    return (~s) & 0xffff

class Client:
    def __init__(s): s.mac = None; s.sport = 50000; s.reqs = []; s.resps = []; s.busy = 0; s.done = 0
    def ip(s, proto, payload):
        h = struct.pack('!BBHHHBBH4s4s', 0x45, 0, 20 + len(payload), 1, 0, 64, proto, 0, CIP, DIP)
        h = h[:10] + struct.pack('!H', csum(h)) + h[12:]
        return s.mac + CMAC + b'\x08\x00' + h + payload
    def tcp(s, flags, data=b'', opt=b''):
        off = (20 + len(opt)) // 4
        t = struct.pack('!HHIIBBHHH', s.sport, 80, s.seq, s.rcv, off << 4, flags, 65535, 0, 0) + opt + data
        rxq.append(s.ip(6, t))
    def start(s):
        if not s.reqs: s.done = 1; return
        s.sport += 1; s.seq = 1000; s.rcv = 0; s.buf = b''; s.busy = 1; s.fin = 0
        s.tcp(0x02, opt=b'\x02\x04\x05\xb4')  # SYN, MSS 1460
    def out(s, f):
        st['tx'] += 1
        typ = f[12:14]
        if typ == b'\x08\x06':  # ARP
            op = struct.unpack('!H', f[20:22])[0]
            if op == 1 and f[38:42] == CIP:
                a = struct.pack('!HHBBH', 1, 0x800, 6, 4, 2) + CMAC + CIP + f[22:28] + f[28:32]
                rxq.append(f[6:12] + CMAC + b'\x08\x06' + a)
            return
        if typ != b'\x08\x00': return
        ihl = (f[14] & 15) * 4; proto = f[23]; p = f[14 + ihl:]
        if proto == 17:
            if struct.unpack('!H', p[0:2])[0] == 68: st['dhcp'] += 1; s.mac = f[6:12]
            return
        if proto != 6 or not s.busy: return
        sp, dp, seq, ack, off, fl = struct.unpack('!HHIIBB', p[:14]); data = p[(off >> 4) * 4:]
        if dp != s.sport: return
        if fl & 0x04: print('RST from device', s.trace, 'got', len(s.buf)); s.busy = 0; s.resps.append(('RST', s.buf, None)); s.start(); return
        if fl & 0x12 == 0x12:  # SYN-ACK
            s.rcv = seq + 1; s.seq += 1
            req = s.reqs[0].encode()
            s.tcp(0x18, req); s.seq += len(req)
            return
        if data and not s.buf: s.snap = bytes(e.u.mem_read(e.var('s_front'), W * H * 4))
        s.trace = (getattr(s, 'trace', []) + [(e.tick, seq - s.rcv, len(data), fl)])[-12:]
        if data:
            if seq == s.rcv: s.buf += data; s.rcv += len(data)
        if fl & 0x01 and seq + len(data) == s.rcv:
            s.rcv += 1
            s.tcp(0x11); s.seq += 1  # ACK + our FIN
            s.resps.append((s.reqs.pop(0), s.buf, getattr(s, 'snap', None))); s.snap = None; s.busy = 0
            s.start(); return
        if data: s.tcp(0x10)

cl = Client()
R = lambda p: 'GET %s HTTP/1.1\r\n\r\n' % p
cl.reqs = [R('/t?d=1&x=146&y=227'), R('/t?d=0&x=146&y=227')] + [R('/x')] * 12 + [R('/fb?s=-1')] + \
          [R('/k?c=L&d=1'), R('/k?c=L&d=0'), R('/k?c=L&d=1'), R('/k?c=L&d=0'), R('/k?c=S&d=1'), R('/k?c=S&d=0')] + [R('/x')] * 6 + [R('/fb?s=-1')]
NREQ = len(cl.reqs)

def txinit(q):
    tab, buf = q.r(1), q.r(2); q.w32(tab, 0); q.w32(tab + 8, buf); q.w32(tab + 12, tab); q.w32(HE + 44, tab); return 0
def rxinit(q):
    tab, buf = q.r(1), q.r(2); q.w32(tab + 8, buf); q.w32(tab + 12, tab); q.w32(HE + 40, tab); return 0
def getrx(q):
    if not rxq: return 1
    f = rxq.pop(0); q.u.mem_write(RXB, f)
    q.w32(HE + 48, RXD); q.w32(HE + 56, 1); q.w32(HE + 60, len(f)); q.w32(HE + 64, RXB)
    q.w32(RXD + 8, RXB); q.w32(RXD + 12, RXD); return 0
def tx(q):
    n = q.r(1); f = bytes(q.u.mem_read(TXB, n)); cl.out(f)
    if cl.reqs and cl.reqs[0] == 'SEQ' and cl.resps:
        k = [r for r in cl.resps if r[0].startswith('GET /fb')]  # next /fb with the frame number we got
        b = k[-1][1]; i = b.find(b'\r\n\r\n') + 4
        cl.reqs[0] = 'GET /fb?s=%d HTTP/1.1\r\n\r\n' % struct.unpack('<I', b[i + 8:i + 12])[0]
    return 0
def phy(q):
    reg = q.r(1); v = {1: 0x782D if st['link'] else 0x7809, 0x1F: 0x1058}.get(reg, 0); q.w32(q.r(2), v); return 0

e.stub('HAL_ETH_DMATxDescListInit', txinit); e.stub('HAL_ETH_DMARxDescListInit', rxinit)
e.stub('HAL_ETH_GetReceivedFrame', getrx); e.stub('HAL_ETH_TransmitFrame', tx); e.stub('HAL_ETH_ReadPHYRegister', phy)
e.h['Sleep'] = lambda q: 'real'
for n in ('PROTOCOL_Reset', 'PROTOCOL_Handler', 'getTime', 'getDate'): e.stub(n, 0)
e.call('CFG_SetParam', (HTTP_ID, 1), quiet=True)

def hk(name):
    a = e.sym[name] & ~1
    e.u.hook_add(UC_HOOK_CODE, lambda u, ad, sz, d: print('HOOK', name, 'tick', e.tick, 'lr', e.where(u.reg_read(UC_ARM_REG_LR))), begin=a, end=a)
for n in ('tcp_rst', 'tcp_abort', 'tcp_abandon', 'tcp_close'): 
    if n in e.sym: hk(n)
for n in ('dhcp_fine_tmr', 'dhcp_coarse_tmr', 'autoip_tmr'):
    e.stub(n, lambda q: 0 if st.get('ip') else 'real')
def link(q): st['link'] = 1
def setip(q): st['ip'] = 1; q.u.mem_write(NETIF + 4, DIP); cl.start()
e.call('MainWnd', (), [('idle', 30), ('shot', 'no cable'), ('do', link), ('idle', 30), ('shot', 'waiting'),
                       ('do', setip), ('idle', 30), ('shot', 'http'), ('idle', 3000), ('shot', 'end')], tmo=900)
print('tx frames', st['tx'], 'dhcp', st['dhcp'], 'left reqs', cl.reqs)

ok = True
for req, b, snap in cl.resps:
    i = b.find(b'\r\n\r\n'); hdr = b[:i].decode('latin1'); body = b[i + 4:]
    if 'X-View' in hdr: print('   ', [l for l in hdr.split('\r\n') if l.startswith('X-View')])
    print('---', req.split('\r\n')[0] if isinstance(req, str) else req, '->', hdr.split('\r\n')[0], len(body), 'bytes')
    if b'Content-Length' in b[:i]:
        cl_len = int([l for l in hdr.split('\r\n') if l.startswith('Content-Length')][0].split(':')[1])
        if cl_len != len(body): print('  LENGTH MISMATCH', cl_len); ok = False
    if req.startswith('GET /fb?s=-1'):
        d = body; assert d[:4] == b'EUFB', d[:16]
        w, h, seq, n = struct.unpack('<HHII', d[4:16]); print('  frame', w, h, 'seq', seq, 'data', n)
        px = []; p = 16
        while p < len(d) and len(px) < w * h:
            hd = d[p]; p += 1; k = (hd & 127) + 1
            if hd & 128:
                for _ in range(k): px.append(d[p] | d[p + 1] << 8); p += 2
            else:
                v = d[p] | d[p + 1] << 8; p += 2; px += [v] * k
        print('  decoded px', len(px), 'consumed', p, 'of', len(d))
        fb = snap
        exp = [((fb[i*4+2] >> 3) << 11) | ((fb[i*4+1] >> 2) << 5) | (fb[i*4] >> 3) for i in range(W * H)]
        bad = sum(1 for a, b2 in zip(px, exp) if a != b2)
        print('  pixel mismatches vs front buffer:', bad)
        ys = sorted(set(i // W for i, (a, b2) in enumerate(zip(px, exp)) if a != b2)); print('  rows', ys[:3], ys[-3:] if ys else '')
        ok &= bad == 0 and len(px) == W * H and p == len(d)
        rgb = bytearray()
        for v in px: rgb += bytes(((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31))
        e.shots.append(('decoded /fb', bytes(rgb)))
    if req.startswith('GET / '): ok &= body.startswith(b'<!DOCTYPE html>')
print('RESULT', 'OK' if ok and len(cl.resps) == NREQ else 'FAIL')
e.sheet(T + '/o/t44_%d.png' % ROT, 2)
