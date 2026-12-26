exec(open('t21.py').read().split("sc=[")[0])
X=lambda i:i*80+38; Y=254
sc=[('idle',5),('tap',10,70),('idle',300),('shot','menu1 STOP'),
    ('tap',X(5),Y),('idle',60),('shot','FAST'),('tap',X(5),Y),('idle',150),('shot','FINE'),('tap',X(5),Y),('idle',60),('shot','STOP again'),
    ('tap',X(2),Y),('idle',10),('shot','STORE'),('tap',X(2),Y),('idle',10),
    ('tap',X(1),Y),('idle',10),('shot','menu2'),('tap',X(4),Y),('idle',20),('shot','menu2 LOGLOG'),('tap',X(4),Y),('idle',20),('tap',X(1),Y),('idle',10),
    ('tap',X(0),Y),('idle',10)]
e.call('PANVSWR2_Proc',(),sc,tmo=3000)
print('err',e.err)
e.sheet(T+'/o/foot.png',2)
