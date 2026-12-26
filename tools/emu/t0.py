from emu import *; import time
e=Emu(); t=time.time(); e.init()
I=[('idle',6)]
a=e.sym['txtbuf'] if 'txtbuf' in e.sym else 0
e.u.mem_write(0x2004F800,struct.pack('<II',14000,10)); e.u.mem_write(0x2004F900,b'00001234\0'+b'\0'*30); e.u.mem_write(0x2004FA00,b'Enter the file name\0')
e.call('PanFreqWindow',(0x2004F800,0x2004F804),I+[('shot','pan')])
e.call('KeyboardWindow',(0x2004F900,8,0x2004FA00),I+[('shot','kbd')])
e.call('GENERATOR_Window_Proc',(),I+[('shot','gen')])
e.call('OSL_CalErrCorr',(),I+[('shot','hw')])
print(time.time()-t); e.sheet(T+r'\s0.png',2)
