exec(open('t11.py').read().split("e.call('SPECTR_FindFreq'")[0])
def cancel(q): q.w32(q.r(0),0); return 0
e.stub('PanFreqWindow',cancel)
sc=[('idle',20),('tap',220,252),('idle',20),('shot','after Cancel (search screen)'),
    ('tap',415,252),('idle',60),('tap',220,252),('idle',60),('shot','after Cancel (graph)'),('tap',36,252),('idle',10),('tap',36,252),('idle',10)]
e.call('SPECTR_FindFreq',(),sc,tmo=2000)
print('f1',e.var('f1'))
e.sheet(T+'/o/findsig7.png',2)
