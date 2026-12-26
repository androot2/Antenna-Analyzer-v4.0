exec(open('t21.py').read().split("sc=[")[0])
ST=[]
def store(q): ST.append(q.r(0)); SH[0]=0.4; return 0
e.stub('StoreRXP',store)
e.stub('LoadRXP',lambda q:1)
def shift_to(v):
    def f(q): SH[0]=v; return 0
    return f
sc=[('idle',5),('tap',10,70),('idle',300),('shot','1 scan @14.1'),
    ('tap',120,258),('idle',10),('tap',200,258),('idle',10),('shot','2 Store mode'),
    ('tap',466,42),('idle',20),('shot','3 tap M1 (store)'),
    ('idle',10),('shot','4 after store: Load mode'),
    ('tap',440,258),('idle',600),('shot','5 Scan: res. moved to 14.5'),
    ('tap',466,42),('idle',30),('shot','6 tap M1 (load)'),
    ('tap',440,258),('idle',600),('shot','7 Scan after load'),
    ('tap',368,258),('idle',200),('tap',466,42),('idle',60),('shot','8 Auto on + M1'),('tap',368,258),('idle',20),
]
e.call('PANVSWR2_Proc',(),sc,tmo=1500)
print('stored',ST,'isMLoaded',[e.r32(e.sym['isMLoaded']+4*i) for i in range(3)],'memMode',e.var('memMode',f='<B'))
e.sheet(T+'/o/mem2.png',2)
