# Sweep: the hidden Frequency() zone (top of the graph) must not catch taps next to M1 / between M1 and M2;
# footer taps during FAST/FINE scans show the pressed look (gradient upside down) at the click
from emu import *
e=Emu(); e.init(0)
F=[0]
def meas(q):
    F[0]=q.r(0); q.tick+=5; return 0
e.stub('DSP_Measure',meas)
e.stub('DSP_MeasuredZ',lambda q:complex(50,0))
e.stub('GEN_SetMeasurementFreq',0)
N=[0]
def freq(q):
    N[0]+=1; return 0
e.stub('Frequency',freq)
P=[]; REC=[0]  # set before the first run: a hook added later misses code already translated by the emulator
def click(q):
    if REC[0]: P.append(q.img())
    return 'real'
e.stub('UI_Click',click)
ok=0; n=0
def check(name,x,y,want):
    global ok,n
    N[0]=0
    e.call('PANVSWR2_Proc',(),[('idle',300),('tap',x,y),('idle',30),('tap',25,255),('idle',10)],tmo=2000,quiet=1)
    r=(N[0]>0)==want; ok+=r; n+=1
    print('%-34s Frequency calls %d  want %s  %s'%(name,N[0],want,'OK' if r else 'FAIL'))
check('left of M1 (448,42)',448,42,False)
check('gap M1/M2 (466,55)',466,55,False)
check('right column top (466,20)',466,20,False)
check('top of the graph (200,40)',200,40,True)
# pressed look at the click: top face row darker than the bottom one (FB_Y 238, FB_H 33)
def pressed(d,cx):
    t=d[(246*480+cx)*3:(246*480+cx)*3+3]; b=d[(266*480+cx)*3:(266*480+cx)*3+3]
    return sum(t)<sum(b)
REC[0]=1
e.call('PANVSWR2_Proc',(),[('idle',300),('tap',440,255),('idle',40),('tap',200,255),('idle',40),('tap',25,255),('idle',20)],tmo=3000,quiet=1)
print('clicks',len(P))
for k,(name,cx) in enumerate((('FAST (stopped)',440),('LOG during the scan',200),('EXIT during the scan',40))):
    r=k<len(P) and pressed(P[k],cx); ok+=r; n+=1
    print('%-34s pressed at the click  %s'%(name,'OK' if r else 'FAIL'))
print('RESULT','OK' if ok==n else 'FAIL','%d/%d'%(ok,n))
