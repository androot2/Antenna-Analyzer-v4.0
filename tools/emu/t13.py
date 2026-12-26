exec(open('t11.py').read().split("e.call('SPECTR_FindFreq'")[0])
e.stub('PanFreqWindow',0)
sc=[('idle',20),('tap',415,252),('idle',60),('shot','Spectrum'),
    ('tap',115,252),('idle',5),('shot','Auto on'),('tap',415,252),('idle',150),('shot','auto running'),
    ('tap',36,252),('idle',30),('shot','after 1 Exit tap'),('tap',36,252),('idle',10)]
e.call('SPECTR_FindFreq',(),sc,tmo=2500)
print('samples',N[0],'err',e.err)
e.sheet(T+'/o/findsig4.png',2)
