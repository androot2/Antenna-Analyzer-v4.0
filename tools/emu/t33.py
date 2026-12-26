exec(open('t2.py').read().split("if __name__=='__main__':")[0].replace('if __name__=="__main__": e=Emu(); e.init(int(sys.argv[1]) if len(sys.argv)>1 else 0)',''))
e=Emu(); e.init(0); common(e)
for f in (500000, 14074000):
    e.call('CFG_SetParam',(3,f),quiet=True); e.call('CFG_SetParam',(19,f),quiet=True)
    e.call('Single_Frequency_Proc',(),[('idle',300),('shot','single %d'%f)],tmo=200)
    e.call('GENERATOR_Window_Proc',(),[('idle',60),('shot','gen %d'%f)],tmo=200)
e.sheet(T+'/o/t33.png',2)
