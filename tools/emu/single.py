from tune import *
from after import after
import sys
P=dict(single=1) if sys.argv[1]=='1' else None
x=np.fromfile('o/x_1050_2500.raw',dtype=np.int16).astype(float)
d=Dec(P)
for a in spectra(x): d.block(a)
d.end_phrase()
print(sys.argv[1],'file:',d.text,'| after:',after(P),'| CER',round(score(P),4),flush=True)
