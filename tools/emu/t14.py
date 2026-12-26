exec(open('t11.py').read().split("e.call('SPECTR_FindFreq'")[0])
FSIG=3601200
e.stub('PanFreqWindow',0)
sc=[('idle',20),('tap',415,252),('idle',60),('shot','1 Spectrum, peak mid'),
    ('tap',115,252),('idle',100),('shot','2 Auto in graph: running'),
    ('tap',300,120),('idle',30),('shot','3 touch graph: Auto stopped'),
    ('tap',220,252),('idle',60),('shot','4 Frequency from graph'),
    ('tap',36,252),('idle',20),('shot','5 Exit -> search screen'),
    ('tap',65,178),('idle',80),('shot','6 One band works'),('tap',36,252),('idle',10)]
e.call('SPECTR_FindFreq',(),sc,tmo=3000)
print('samples',N[0])
e.sheet(T+'/o/findsig6.png',3)
