from emu import *
e=Emu(); e.init(int(sys.argv[1]) if len(sys.argv)>1 else 0)
I=[('idle',6)]
def S(n): return [('shot',n)]
e.u.mem_write(0x2004F800,struct.pack('<II',14000,10)); e.u.mem_write(0x2004F900,b'00001234\0'+b'\0'*30); e.u.mem_write(0x2004FA00,b'Enter the file name\0')
e.call('PanFreqWindow',(0x2004F800,0x2004F804),I+S('pan')+[('tap',440,240)]+I+S('pan+10')+[('tap',32,70),('tap',90,70)]+I+S('digits'))
e.call('KeyboardWindow',(0x2004F900,8,0x2004FA00),I+S('kbd')+[('tap',30,160),('tap',80,160)]+I+S('typed'))
e.u.mem_write(0x2004F900,b' '*20+b'\0')
e.call('KeyboardWindow',(0x2004F900,20,0x2004FA00),I+[('tap',76,160)]*12+I+S('kbd20'))
def scan(e):
    cb=e.r(0); e.pcb=cb; return None
# scans: shorten by calling the progress callback through a stub that returns at once
e.stub('OSL_GetSelected',0); e.stub('OSL_IsErrCorrLoaded',1); e.stub('OSL_ScanShort',0); e.stub('OSL_ScanLoad',0); e.stub('OSL_ScanErrCorr',0); e.stub('OSL_ScanTXCorr',0); e.stub('OSL_ScanTXAttenuator',0)
e.stub('OSL_ScanOpen',lambda q:(q.u.reg_write(UC_ARM_REG_R0,45),q.u.reg_write(UC_ARM_REG_PC,q.sym['progress_cb']|1),'real')[2])
e.call('OSL_CalWnd',(),I+S('osl')+[('tap',100,80)]+I+[('tap',100,140)]+I+S('osl2')+[('tap',100,210)]+I+S('osl3'))
e.call('OSL_CalErrCorr',(),I+S('hw')+[('tap',100,170)]+I+S('hw2'))
e.call('OSL_CalTXCorr',(),I+S('s21')+[('tap',100,80)]+I+S('s21b')+[('tap',100,150)]+I+S('s21c'))
e.sheet(T+'/o/s1_%s.png'%(sys.argv[1] if len(sys.argv)>1 else '0'),3)
