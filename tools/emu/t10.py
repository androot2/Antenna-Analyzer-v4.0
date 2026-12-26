exec(open('t9.py').read().split('XT=None')[0])
for n in list(e.h):
    if 'si5351' in n.lower() or n in ('set_multisynth_alt',) or n.startswith('GEN_'): e.stub(n,'real')
e.call('GEN_Init',(),[],tmo=60,quiet=1)
e.call('GEN_SetMeasurementFreq',(7100000,),[],tmo=60,quiet=1); e.call('GEN_SetClk2Freq',(7100000,),[],tmo=60,quiet=1)
print('reg3 before',hex(REG[3]))
e.call('AMMOD_Start',(),[],tmo=60,quiet=1); print('start',e.r(0),'AM running',e.var('s_am'),'ARR',e.r32(0x4000142C))
for i in range(4):
    e.call('TIM7_IRQHandler',(),[],tmo=5,quiet=1)
    m=e.r32(0x400260A0+12); n=e.r32(0x400260A0+4); d=bytes(e.u.mem_read(m,n))
    print(' ISR',i,'bytes',d.hex(),'CR2',hex(e.r32(0x40005404)))
e.call('FMMOD_Stop',(),[],tmo=50,quiet=1); print('reg3 after stop',hex(REG[3]))
e.call('GENERATOR_Window_Proc',(),[('idle',5),('tap',348,253),('idle',45),('shot','AM on'),('tap',436,253),('idle',30),('shot','FM after AM'),('tap',436,253),('idle',8),('shot','off'),('tap',38,253),('idle',5)],tmo=900)
e.sheet(T+'/o/gen_am.png',3)
