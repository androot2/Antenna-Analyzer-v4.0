from emu import *
from t2 import common,I,S
def run(e,which):
    common(e)
    e.stub('SSTV_Decode',0,True)
    if which=='pan':
        e.call('PANVSWR2_Proc',(),I+S('pan')+[('tap',445,259)]+[('idle',500)]+S('scan')+[('tap',120,259)]+I+S('store')+[('tap',466,112)]+I+S('m1')+[('tap',72,259)]+I+S('menu2'),tmo=240)
        e.call('PANVSWR2_Proc',(),I+[('tap',300,120)]+I+S('type'),tmo=100)
        e.call('MultiSWR_Proc',(),[('idle',40)]+S('multi'),tmo=240)
        e.call('Quartz_proc',(),I+S('quartz')+[('tap',200,250)]+I+[('tap',60,22)]+I+S('q2')+[('tap',200,250)]+[('idle',10)]+S('q3')+[('tap',200,250)]+[('idle',10)]+S('q4'),tmo=100)
    if which=='fft':
        e.call('SPECTR_FindFreq',(),I+S('find')+[('tap',115,252)]+I+S('auto'),tmo=100)
        e.stub('OSL_IsTXCorrLoaded',1); e.stub('OSL_CorrectTX',lambda q:'real'); e.call('Track_Proc',(),I+S('s21')+[('tap',90,255)]+I+S('s21 scan')+[('tap',450,255)]+I+S('s21 auto'),tmo=240)
        e.call('AUDIOFFT_Proc',(),I+S('dsp'),tmo=100)
        e.call('SSTV_Proc',(),I+S('sstv'),tmo=100)
    if which=='lc':
        e.call('Measure_LCR_Proc',(),[('idle',40)]+S('lc')+[('tap',440,110)]+[('idle',30)]+S('lc short')+[('tap',440,220)]+I+S('lc3'),tmo=200)
        e.call('WeakSignal_Proc',(),[('idle',20)]+S('wspr')+[('tap',200,250)]+I+S('wspr2'),tmo=200)
    if which=='msg':
        names=['%04d.bmp'%i for i in range(1,8)]; st={'n':0}
        def od(q): st['n']=0; return 0
        def rd(q):
            p=q.r(1); n=st['n']; st['n']+=1; off=e.fno
            q.u.mem_write(p,b'\0'*64)
            if n<len(names): q.u.mem_write(p,struct.pack('<IHHB',391734,0x5D91,0x6000,0x20)); q.u.mem_write(p+off,names[n].encode()+b'\0')
            return 0
        e.fno=9; e.stub('f_opendir',od); e.stub('f_readdir',rd); e.stub('USBD_Proc',lambda q:'real')
        e.call('Reload_Proc',(),I+S('reload')+[('tap',425,200)]+I+S('delete')+[('tap',150,175)]+I+S('list'),tmo=100)
        e.stub('f_opendir',5); e.call('Reload_Proc',(),I+S('nodir'),tmo=60)
        if 'USBD_Proc' in e.sym: e.call('USBD_Proc',(),I+S('usb'),tmo=100)
        e.u.mem_write(0x2004F800,b'Screenshot not saved\0'); e.u.mem_write(0x2004F900,b'Cannot create /aa/snapshot/0001.bmp\n(error 3). Check the SD card.\0')
        e.call('WARNING',(0x2004F800,0x2004F900),I+S('warn'),tmo=60)
        e.call('WARNING_HOME',(0x2004F800,0x2004F900),I+S('warn home'),tmo=60)
if __name__=='__main__':
    day=int(sys.argv[2]); e=Emu(); e.init(day)
    run(e,sys.argv[1]); e.sheet(os.path.join(T,'o','%s%d.png')%(sys.argv[1],day),3)
