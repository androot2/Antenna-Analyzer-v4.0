exec(open('t11.py').read().split("e.call('SPECTR_FindFreq'")[0])
e.stub('PanFreqWindow',0)
sc=[('idle',20),('shot','start'),('tap',65,178),('idle',4),('shot','searching'),('idle',80),('shot','One band result'),
    ('tap',319,252),('idle',10),('shot','Test on'),('tap',319,252),('idle',10),('shot','Test off'),
    ('tap',220,252),('idle',10),('shot','after Frequency')]
e.call('SPECTR_FindFreq',(),sc,tmo=1500)
print('samples',N[0])
e.sheet(T+'/o/findsig2.png',3)
FSIG=99e6
e2=None
