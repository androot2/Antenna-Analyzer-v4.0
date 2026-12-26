from emu import *
if __name__=="__main__": e=Emu(); e.init(int(sys.argv[1]) if len(sys.argv)>1 else 0)
I=[('idle',6)]
def S(n): return [('shot',n)]
import cmath
def common(e):
    e.f=14e6
    def meas(q):
        if q.r(0): q.f=q.r(0)
        return 0
    e.stub('DSP_Measure',meas); e.stub('DSP_MeasureLC',meas); e.stub('DSP_MeasureTrack',lambda q:(meas(q),0.1)[1])
    e.stub('DSP_MeasuredZ',lambda q:complex(38+12*math.sin(q.f/4e5),-22+35*math.sin(q.f/3e6)))
    e.stub('DSP_MeasuredMagVmv',120.0); e.stub('DSP_MeasuredMagImv',60.0); e.stub('DSP_MeasuredDiffdB',2.1); e.stub('DSP_MeasuredPhaseDeg',12.0); e.stub('DSP_Sample',0)
    e.stub('GEN_GetLastFreq',14000000,True); e.stub('OSL_CorrectZ',None and 0 or (lambda q:complex(0,0)),True)
if __name__=='__main__':
    common(e)
    e.call('GENERATOR_Window_Proc',(),[('idle',110)]+S('gen')+[('tap',435,18)]+I+S('gen+')+[('tap',348,250)]+[('idle',40)]+S('AM'))
    e.call('Single_Frequency_Proc',(),[('idle',400)]+S('single')+[('tap',330,75)]+[('idle',400)]+S('match'))
    e.call('Tune_SWR_Proc',(),[('idle',40)]+S('tune')+[('tap',340,250)]+I+[('tap',250,250)]+[('idle',10)]+S('tune2'))
    e.call('TDR_Proc',(),I+S('tdr')+[('tap',320,255)]+I+S('tdr scan')+[('tap',20,180,12)]+I+[('tap',120,255)]+I+S('vf')+[('tap',60,20)]+I+S('tdr3'),tmo=200)
    e.sheet(T+'/o/s2_%s.png'%(sys.argv[1] if len(sys.argv)>1 else '0'),3)
