import sys,os,struct,zlib,math
T=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,os.path.join(T,'pylib'))
from unicorn import *; from unicorn.arm_const import *
from elftools.elf.elffile import ELFFile
ELF=os.path.join(T,'..','..','bin','Release','F7Discovery.elf')
W,H=480,272
class Done(Exception): pass
def png(path,w,h,rgb):
    raw=b''.join(b'\0'+rgb[y*w*3:(y+1)*w*3] for y in range(h))
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(raw,6))+c(b'IEND',b''))
class Emu:
    def __init__(s,elf=ELF):
        e=ELFFile(open(elf,'rb')); s.sym={}; s.size={}
        for y in e.get_section_by_name('.symtab').iter_symbols():
            if y['st_info']['type'] in('STT_FUNC','STT_OBJECT','STT_NOTYPE') and y.name and not y.name.startswith('$'):
                if y.name not in s.sym or y['st_info']['bind']=='STB_GLOBAL': s.sym[y.name]=y['st_value']; s.size[y.name]=y['st_size']
        u=s.u=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS); u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
        for a,n in((0,0x100000),(0x08000000,0x200000),(0x20000000,0x80000),(0x40000000,0x20000000),(0x60000000,0x100000),(0xC0000000,0x1000000),(0xA0000000,0x10000),(0x90000000,0x1000000),(0xF0000000,0x1000)): u.mem_map(a,n)
        try:u.mem_map(0xE0000000,0x100000)
        except Exception as x: print('scs',x)
        for g in e.iter_segments():
            if g['p_type']=='PT_LOAD' and g['p_filesz']:
                d=g.data(); u.mem_write(g['p_vaddr'],d)
                if g['p_paddr']!=g['p_vaddr']: u.mem_write(g['p_paddr'],d)
        u.mem_write(0xE000ED88,struct.pack('<I',0xF<<20))
        try:u.reg_write(UC_ARM_REG_C1_C0_2,0xF<<20)
        except Exception: pass
        u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
        s.tick=1000; s.h={}; s.script=[]; s.cur=None; s.log=[]; s.polls=0; s.missing=set(); s.err=None
        u.hook_add(UC_HOOK_MEM_WRITE,s._dw,begin=0x4002B000,end=0x4002B003)
        u.hook_add(UC_HOOK_MEM_READ,s._dr,begin=0x4002B000,end=0x4002B003)
        u.hook_add(UC_HOOK_MEM_READ,lambda u,a,ad,sz,v,d:u.mem_write(0x40016824,b'\0\0\0\0'),begin=0x40016824,end=0x40016827)
        u.hook_add(UC_HOOK_MEM_INVALID,s._bad)
        u.hook_add(UC_HOOK_INTR,s._intr)
        s.stub('Sleep',s._sleep); s.stub('HAL_Delay',s._sleep); s.stub('HAL_GetTick',s._tick)
        s.stub('BSP_TS_GetState',s._ts); s.stub('LCD_IsOff',0)
        for n in s.sym:
            if n.startswith(('BSP_LCD_','UB_TIMER','HAL_','BSP_SD_','BSP_AUDIO','BSP_LED','GEN_','AAUART_','HS_','si5351','SI5351','USBD_')) and n not in s.h: s.stub(n,0,True)
        for n in ('f_open','f_stat','f_opendir','f_mkdir','f_unlink','f_mount','f_readdir','f_getfree'): s.stub(n,4,True)
        for n in ('f_read','f_write','f_close','f_closedir','f_lseek','f_sync','CFG_Flush','CRASH','CRASHF','SET_PTT'): s.stub(n,0,True)
        s.sp=0x2004F000-0x100
    def stub(s,name,v=0,quiet=False):
        a=s.sym.get(name)
        if a is None:
            if not quiet: print('no symbol',name)
            return
        f=v if callable(v) else (lambda e,v=v:v)
        if name not in s.h: s.u.hook_add(UC_HOOK_CODE,s._fn,name,begin=a&~1,end=a&~1)
        s.h[name]=f
    def _fn(s,u,addr,sz,name):
        try: r=s.h[name](s)
        except Done: u.emu_stop(); s.done=1; return
        if r=='real': return
        if r is not None:
            if isinstance(r,float): u.reg_write(UC_ARM_REG_S0,struct.unpack('<I',struct.pack('<f',r))[0])
            elif isinstance(r,complex):
                for q,v in((UC_ARM_REG_S0,r.real),(UC_ARM_REG_S1,r.imag)): u.reg_write(q,struct.unpack('<I',struct.pack('<f',v))[0])
            else: u.reg_write(UC_ARM_REG_R0,r&0xffffffff)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR)|1)
    def r(s,n): return s.u.reg_read([UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3][n])
    def w32(s,a,v): s.u.mem_write(a,struct.pack('<I',v&0xffffffff))
    def r32(s,a): return struct.unpack('<I',s.u.mem_read(a,4))[0]
    def var(s,n,v=None,f='<I'):
        a=s.sym[n]
        if v is None: return struct.unpack(f,s.u.mem_read(a,struct.calcsize(f)))[0]
        s.u.mem_write(a,struct.pack(f,v))
    def cstr(s,a): 
        b=bytes(s.u.mem_read(a,200)); return b.split(b'\0')[0].decode('latin1')
    def _sleep(s,e): s.tick+=s.r(0); return 0
    def _tick(s,e): s.tick+=1; return s.tick
    def _bad(s,u,acc,ad,sz,v,d):
        s.err='bad access %x pc=%x lr=%x'%(ad,u.reg_read(UC_ARM_REG_PC),u.reg_read(UC_ARM_REG_LR)); return False
    def _intr(s,u,n,d): s.err='intr %d pc=%x %s'%(n,u.reg_read(UC_ARM_REG_PC),s.where(u.reg_read(UC_ARM_REG_PC))); u.emu_stop()
    def where(s,pc):
        b=None
        for n,a in s.sym.items():
            a&=~1
            if a<=pc<a+max(s.size[n],1): return n
        return hex(pc)
    def _dw(s,u,acc,ad,sz,v,d):
        if not v&1: return
        g=lambda o:s.r32(0x4002B000+o)
        nlr=g(0x44); w=(nlr>>16)&0x3fff; h=nlr&0xffff; dst=g(0x3C); oor=g(0x40)
        if v&0x30000==0x30000:
            row=struct.pack('<I',g(0x38))*w
            for y in range(h): u.mem_write(dst+y*(w+oor)*4,row)
        elif (v>>16)&3==1 and g(0x34)&7==2:   # ARGB8888 -> RGB565
            src=g(0x0C); fo=g(0x10)
            for y in range(h):
                d=struct.unpack('<%dI'%w,bytes(u.mem_read(src+y*(w+fo)*4,w*4)))
                o=struct.pack('<%dH'%w,*[((c>>8)&0xF800)|((c>>5)&0x07E0)|((c>>3)&0x1F) for c in d])
                u.mem_write(dst+y*(w+oor)*2,o)
        else:
            src=g(0x0C); fo=g(0x10)
            for y in range(h): u.mem_write(dst+y*(w+oor)*4,bytes(u.mem_read(src+y*(w+fo)*4,w*4)))
    def _dr(s,u,acc,ad,sz,v,d): s.w32(0x4002B000,s.r32(0x4002B000)&~1)
    def _ts(s,e):
        s.polls+=1
        p=s.r(0)
        while True:
            if s.cur is None:
                if not s.script: raise Done()
                s.cur=list(s.script.pop(0))
            k=s.cur
            if k[0]=='shot': s.shot(k[1]); s.cur=None; continue
            if k[0]=='do': k[1](s); s.cur=None; continue
            if k[0]=='idle':
                if k[1]<=0: s.cur=None; continue
                k[1]-=1; s.u.mem_write(p,b'\0'); return 0
            if k[0]=='press':
                s.cur=None; s.u.mem_write(p,b'\1'); s.u.mem_write(p+2,struct.pack('<H',k[1])); s.u.mem_write(p+12,struct.pack('<H',k[2])); return 0
            if k[0]=='tap':
                if len(k)==3: k.append(3)
                if k[3]<=0: s.cur=['idle',4]; continue
                k[3]-=1; s.u.mem_write(p,b'\1'); s.u.mem_write(p+2,struct.pack('<H',k[1])); s.u.mem_write(p+12,struct.pack('<H',k[2])); return 0
    def img(s):
        a=s.var('s_front') if s.var('s_copyPending',f='<B') else s.var('s_back')
        d=bytes(s.u.mem_read(a,W*H*4)); o=bytearray(W*H*3); o[0::3]=d[2::4]; o[1::3]=d[1::4]; o[2::3]=d[0::4]
        if d[3::4].count(255)!=W*H:                # not opaque: invisible on the device, magenta here
            print('NOT OPAQUE',W*H-d[3::4].count(255),'pixels')
            for i,a in enumerate(d[3::4]):
                if a!=255: o[3*i:3*i+3]=b'\xff\0\xff'
        return bytes(o)
    def shot(s,name): s.shots.append((name,s.img()))
    shots=[]
    def call(s,name,args=(),script=(),tmo=120,quiet=False):
        s.script=list(script); s.cur=None; s.done=0; s.err=None
        u=s.u; u.reg_write(UC_ARM_REG_SP,s.sp)
        for q,v in zip((UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3),args): u.reg_write(q,v&0xffffffff)
        u.mem_write(0xF0000000,b'\xfe\xe7'); u.reg_write(UC_ARM_REG_LR,0xF0000001)
        try: u.emu_start(s.sym[name]|1,0xF0000000,timeout=int(tmo*1e6))
        except UcError as x: s.err=s.err or str(x)
        pc=u.reg_read(UC_ARM_REG_PC)
        st='done' if s.done else ('returned' if pc&~1==0xF0000000 else 'STOPPED at %s'%s.where(pc))
        if not quiet or s.err or st.startswith('STOP'): print(name,st,s.err or '', 'left',len(s.script))
        return u.reg_read(UC_ARM_REG_R0)
    def init(s,day=0):
        s.call('LCD_Init',quiet=True)
        s.var('s_initialized',1,'<B')
        s.stub('WARNING',0); s.call('CFG_Init',script=[('idle',10**6)],quiet=True); s.h['WARNING']=lambda e:'real'
        s.var('ColourSelection',day,'<B'); s.call('SetColours',quiet=True)
    def sheet(s,path,cols=3,scale=1):
        n=len(s.shots); rows=(n+cols-1)//cols; g=6; w=cols*(W+g)+g; h=rows*(H+g)+g
        o=bytearray(b'\x80'*(w*h*3))
        for i,(nm,d) in enumerate(s.shots):
            x=g+(i%cols)*(W+g); y=g+(i//cols)*(H+g)
            for j in range(H): q=((y+j)*w+x)*3; o[q:q+W*3]=d[j*W*3:(j+1)*W*3]
        png(path,w,h,bytes(o)); print(path,[a for a,_ in s.shots]); s.shots=[]
