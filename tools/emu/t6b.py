from emu import *
import random
random.seed(3)
e=Emu(); e.init(0)
def P(x,y,n=3): return ('tap',y,271-x,n)   # portrait -> landscape (PORTRAIT_CW)
LEFT=(49,401); ROT=(136,401); RIGHT=(223,401); DOWN=(70,452); DROP=(202,452); PAUSE=(230,311); EXIT=(230,351)
S=lambda n:('shot',n)
def setup(q):
    b=q.sym['s_board']
    for r in range(14,20):
        row=bytes([(r+c)%7+1 for c in range(9)])+b'\0'
        if r<16: row=bytes([(r+c)%7+1 if c in (0,1,2,7) else 0 for c in range(10)])
        q.u.mem_write(b+r*10,row)
    q.var('s_piece',0); q.var('s_rot',1); q.var('s_x',7); q.var('s_y',0)
sc=[('idle',5),('do',setup),P(*LEFT),('idle',3),S('setup (I over the gap)'),P(*RIGHT),('idle',3),P(*DROP),('idle',4),S('4 lines cleared')]
sc+=[P(*EXIT)]
e.call('TETRIS_Proc',(),sc,tmo=600)
print('score',e.var('s_score'),'lines',e.var('s_lines'))
# portrait sheet
import struct,zlib
sh=e.shots; W2,H2=272,480; g=6; cols=4; rows=(len(sh)+cols-1)//cols
w=cols*(W2+g)+g; h=rows*(H2+g)+g; o=bytearray(b'\x80'*(w*h*3))
for i,(nm,d) in enumerate(sh):
    ox=g+(i%cols)*(W2+g); oy=g+(i//cols)*(H2+g)
    for y in range(H2):
        row=bytearray(W2*3)
        for x in range(W2):
            q=((271-x)*480+y)*3; row[x*3:x*3+3]=d[q:q+3]
        p=((oy+y)*w+ox)*3; o[p:p+W2*3]=row
png(T+'/o/tetris2.png',w,h,bytes(o)); print([n for n,_ in sh])
print('score',e.var('s_score'),'lines',e.var('s_lines'),'over',e.var('s_over'))
