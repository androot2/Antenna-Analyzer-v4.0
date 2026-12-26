from emu import *
e=Emu(); e.init(0)
a=0x20040000
for t in ["EXIT","MENU","LOAD","STORE","TYPE","SNAP","FAST","FINE","STOP","LOG","LOGLOG","FREQ","M1","Z+"]:
    e.u.mem_write(a,t.encode()+b'\0')
    for f in (0,1):
        e.call('FONT_GetStrPixelWidth',(f,a),[],tmo=5,quiet=1); print(t,'FRAN' if f==0 else 'BIG',e.r(0),end='  ')
    print()
