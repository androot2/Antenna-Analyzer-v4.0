exec(open('t21.py').read().split("sc=[")[0])
sc=[('idle',5),('tap',10,70),('idle',300),('shot','auto cursor at min'),
    ('tap',120,220),('idle',10),('shot','cursor left half'),
    ('tap',380,220),('idle',10),('shot','cursor right half'),
    ('tap',240,120),('idle',10),('tap',240,120),('idle',10),('tap',240,120),('idle',10),('shot','R/X'),('tap',240,120),('idle',10),
    ('shot','S11'),('tap',240,120),('idle',10),('shot','Smith'),('tap',25,258),('idle',10)]
e.call('PANVSWR2_Proc',(),sc,tmo=2000)
e.sheet(T+'/o/cbox2.png',2)
