exec(open('t21.py').read().split("sc=[")[0])
X=lambda i:i*80+38; Y=254
e.stub('SCREENSHOT_SelectFileName', lambda q: e.var('s_fn_dummy') if False else 0x20040000)
e.u.mem_write(0x20040000,b'snap01\0')
CNT=[0]
def sv(q):
    CNT[0]+=1; return 0
for n in ('SCREENSHOT_DeleteOldest',): e.stub(n,0)
for n in ('SCREENSHOT_Save','SCREENSHOT_SavePNG'): e.stub(n,sv)
for n in ('f_open','f_write','f_close','f_mkdir'): e.stub(n,0)
e.stub('Sleep',0)
sc=[('idle',5),('tap',10,70),('idle',300)]+[x for k in range(4) for x in (('tap',X(5),Y),('idle',40),('shot','run%d'%k))]+[('tap',X(1),Y),('idle',10),('shot','menu2'),
    ('tap',X(4),Y),('idle',30),('shot','after SNAP'),('tap',X(4),Y),('idle',30),('shot','SNAP again'),('tap',X(0),Y),('idle',10)]
e.call('PANVSWR2_Proc',(),sc,tmo=3000)
print('shots saved',CNT[0]); e.sheet(T+'/o/snap.png',3)
