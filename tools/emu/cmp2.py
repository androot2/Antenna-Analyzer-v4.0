from sim import *
import sys
x=np.fromfile(sys.argv[1],dtype=np.int16).astype(float)
A=spectra(x); d=Dec(None); prev=0
for i,a in enumerate(A):
    e=d.block(a)
    if d.key and not prev and i*T_BLK>39000:
        print('t=%.2fs tone=%d sig=%.4f noise=%.4f ratio=%.1f e=%.4f dot=%.0f'%(i*T_BLK/1000,d.tone,d.sig,d.noise,d.sig/d.noise,e,d.dot))
    prev=d.key
print(len(A)*T_BLK/1000)
