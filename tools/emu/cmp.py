from sim import *
import sys
x=np.fromfile(sys.argv[1],dtype=np.int16).astype(float)
A=spectra(x); d=Dec(None); ks=[]
for a in A: d.block(a); ks.append(d.key)
d.end_phrase(); print('MODEL:',d.text)
