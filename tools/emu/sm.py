from tune import *
from tune2 import noise_only
import sys
for sm in [float(v) for v in sys.argv[1:]]:
    P=dict(smooth=sm) if sm else None
    print(sm, round(score(P),4), noise_only(P), flush=True)
