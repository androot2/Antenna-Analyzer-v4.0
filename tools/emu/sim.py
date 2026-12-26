"""Python model of morse.c (same maths) to study the decoder quickly."""
import sys, os, math, random
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pylib'))
import numpy as np

FS = 15997.02
NBLK, HOP = 256, 128
T_BLK = HOP * 1000.0 / FS
F_LO, F_STEP, NBIN = 300.0, 25.0, 37
TAB = {'A':'.-','B':'-...','C':'-.-.','D':'-..','E':'.','F':'..-.','G':'--.','H':'....','I':'..','J':'.---','K':'-.-','L':'.-..','M':'--','N':'-.','O':'---','P':'.--.','Q':'--.-','R':'.-.','S':'...','T':'-','U':'..-','V':'...-','W':'.--','X':'-..-','Y':'-.--','Z':'--..','0':'-----','1':'.----','2':'..---','3':'...--','4':'....-','5':'.....','6':'-....','7':'--...','8':'---..','9':'----.','?':'..--..','/':'-..-.','=':'-...-'}
REV = {v: k for k, v in TAB.items()}


def keying(text, wpm, jitter=0.0, rnd=random):
    d = 1.2 / wpm; out = []
    for w in text.split(' '):
        for i, c in enumerate(w):
            for j, s in enumerate(TAB[c]):
                out.append((1, d * (1 if s == '.' else 3) * (1 + rnd.uniform(-jitter, jitter))))
                if j < len(TAB[c]) - 1: out.append((0, d * (1 + rnd.uniform(-jitter, jitter))))
            if i < len(w) - 1: out.append((0, 3 * d))
        out.append((0, 7 * d))
    return out


def audio(segs, ftone, amp, noise, seed=1, edge=0.004):
    rng = np.random.default_rng(seed)
    key = np.concatenate([np.full(int(L * FS), on, float) for on, L in segs])
    k = int(edge * FS); env = np.convolve(key, np.ones(k) / k, 'same')
    n = np.arange(len(key)); ph = 2 * np.pi * ftone / FS * n
    return amp * env * np.sin(ph) + rng.normal(0, noise, len(key)) + 600 * np.sin(ph * 0.31)


def spectra(x):
    """Amplitude per bin every HOP samples, like the two staggered Goertzel sets"""
    x = x / 32768.0  # same scale as (L+R)/65536 with L=R
    win = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(NBLK) / NBLK)
    f = F_LO + F_STEP * np.arange(NBIN)
    E = np.exp(-2j * np.pi * np.outer(f / FS, np.arange(NBLK)))  # NBIN x NBLK
    # set 0 ends blocks at 256, 512...; set 1 (starts at 128) ends at 384, 640...
    ends = np.arange(NBLK, len(x) + 1, HOP)
    frames = np.stack([x[e - NBLK:e] * win for e in ends])
    return np.abs(frames @ E.T) * (4.0 / NBLK)


class Dec:
    def __init__(s, P=None):
        s.P = dict(snr=4.0, hi=0.55, lo=0.35, deb=2, sigdec=0.995, hist=10, chr=2.0, wrd=5.0)
        if P: s.P.update(P)
        s.tone = int((700 - F_LO) / F_STEP); s.auto = 1
        s.sig = s.noise = 0.0; s.key = 0; s.cnt = 0; s.blk = 0; s.ton = s.toff = 0
        s.dot = 60.0; s.marks = []; s.gaps = []; s.score = np.zeros(NBIN)
        s.pl = []; s.pg = []; s.inchar = 0; s.wp = 0; s.gp = 0.0
        s.text = ''; s.ph0 = 0; s.events = []; s.char0 = 0

    def upd(s):
        m = s.marks
        if len(m) < 2: return
        mn, mx = min(m), max(m)
        if mx >= 2 * mn:
            thr = (mn + mx) / 2; dot, dash = mn, mx
            for _ in range(4):
                a = [v for v in m if v < thr]; b = [v for v in m if v >= thr]
                if not a or not b: break
                dot = sum(a) / len(a); dash = sum(b) / len(b); thr = (dot + dash) / 2
            est = 0.5 * (dot + dash / 3)
        else:
            if len(s.gaps) < 3: return
            g = sorted(s.gaps); gap = g[len(g) // 4]; avg = (mn + mx) / 2
            est = avg / 3 if avg > 2 * gap else avg
        s.dot = min(400, max(20, 0.6 * s.dot + 0.4 * est))

    def ptext(s, n, word):
        out = ''; code = ''
        for i in range(n + 1):
            if i == n or (i > 0 and s.pg[i] > s.P['chr'] * s.dot):
                if code: out += REV.get(code, '*'); code = ''
                if i < n and s.pg[i] > s.P['wrd'] * s.dot: out += ' '
            if i < n: code += '.' if s.pl[i] < 2 * s.dot else '-'
        if word: out += ' '
        return out

    def decode(s, word):
        n = 0 if (s.P.get('single') and len(s.pl) == 1) else len(s.pl)
        s.text = s.text[:s.ph0] + s.ptext(n, word and n > 0)

    def trim(s, keep):
        # the marks before keep are final; keep starts a character
        word = keep < len(s.pl) and s.pg[keep] > s.P['wrd'] * s.dot or (keep == len(s.pl) and s.gp > s.P['wrd'] * s.dot)
        s.text = s.text[:s.ph0] + s.ptext(keep, word); s.ph0 = len(s.text)
        s.pl = s.pl[keep:]; s.pg = s.pg[keep:]; s.char0 -= keep

    def end_phrase(s):
        if s.P.get('single') and len(s.pl) == 1: s.decode(0)
        elif s.pl and s.text and s.text[-1] != ' ': s.decode(1)
        s.pl = []; s.pg = []; s.inchar = s.wp = 0; s.ph0 = len(s.text)

    def keydown(s, t):
        gap = (t - s.toff) * T_BLK
        if s.pl and gap > 10 * s.dot and gap > 1000:
            s.end_phrase(); s.marks = []; s.gaps = []
        elif gap < 10 * s.dot:
            s.gaps = (s.gaps + [gap])[-s.P['hist']:]
        s.gp = gap; s.ton = t; s.events.append(('gap', gap))

    def keyup(s, t):
        L = (t - s.ton) * T_BLK; s.toff = t; s.events.append(('mark', L))
        if L > 12 * s.dot and L > 1000: return
        s.marks = (s.marks + [L])[-s.P['hist']:]; s.upd()
        newchar = not s.pl or s.gp > s.P['chr'] * s.dot
        if len(s.pl) == 48: s.trim(len(s.pl) if newchar else s.char0)
        if newchar: s.char0 = len(s.pl)
        s.pl.append(L); s.pg.append(s.gp if s.pl[:-1] else 0.0); s.inchar = 1; s.wp = 0

    def block(s, amp):
        s.blk += 1
        s.score = np.maximum(s.score * 0.99, amp)
        if s.auto and not s.key:
            b = int(np.argmax(s.score)); med = np.sort(s.score)[NBIN // 2]
            if b != s.tone and s.score[b] > 4 * med and s.score[b] > 1.4 * s.score[s.tone]: s.tone = b
        t = s.tone; e = amp[t] if s.P.get('center') else amp[max(t - 1, 0):t + 2].max()
        if s.P.get('smooth'):
            s.eh = (getattr(s, 'eh', []) + [e])[-4:]
            M = int(min(4, max(1, s.dot / s.P['smooth'])))
            e = sum(s.eh[-M:]) / len(s.eh[-M:])
        if s.noise <= 0: s.noise = s.sig = e
        dec = s.P['sigdec']
        if s.P.get('fastdec') and not s.key and (s.blk - s.toff) * T_BLK > 7 * s.dot:
            dec = s.P['fastdec']  # a long silence: the station has stopped
        s.sig = e if e > s.sig else s.sig * dec
        if e < s.noise: s.noise = 0.7 * s.noise + 0.3 * e
        elif not s.key: s.noise = 0.97 * s.noise + 0.03 * e
        s.noise = max(s.noise, 1e-7)
        raw = 0
        if s.sig > s.P['snr'] * s.noise:
            thr = s.noise + (s.P['lo'] if s.key else s.P['hi']) * (s.sig - s.noise); raw = int(e > thr)
        if raw != s.key:
            s.cnt += 1
            if s.cnt >= s.P['deb']:
                s.key = raw; s.cnt = 0
                (s.keydown if raw else s.keyup)(s.blk - 1)
        else: s.cnt = 0
        if not s.key:
            gap = (s.blk - s.toff) * T_BLK
            if s.inchar and gap > s.P['chr'] * s.dot: s.decode(0); s.inchar = 0; s.wp = 1
            if s.wp and gap > s.P['wrd'] * s.dot: s.decode(1); s.wp = 0
        return e


def run(text_segs, ftone=740, amp=3000, noise=800, P=None, seed=1, verbose=False):
    x = audio(text_segs, ftone, amp, noise, seed)
    A = spectra(x); d = Dec(P); env = []
    for a in A: env.append(d.block(a))
    d.end_phrase()
    return d, np.array(env)


if __name__ == '__main__':
    rnd = random.Random(1)
    LONG = [(0, 1.0)] + keying('CQ CQ CQ DE SP9ABC SP9ABC PSE K', 25, 0, rnd) + keying('SP9ABC DE DL1XYZ GM OM TNX FER CALL UR RST 599 599 NAME IS HANS QTH NR BERLIN HW CPY', 25, 0.1, rnd) + [(0, 1.0)]
    d, env = run(LONG)
    print(d.text)
    ev = d.events
    print('marks', [round(v) for k, v in ev if k == 'mark'][:60])
    print('gaps ', [round(v) for k, v in ev if k == 'gap'][:60])
