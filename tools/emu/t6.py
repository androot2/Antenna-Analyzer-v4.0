from emu import *
import random
random.seed(3)
e=Emu(); e.init(0)
def P(x,y,n=3): return ('tap',y,271-x,n)   # portrait -> landscape (PORTRAIT_CW)
LEFT=(49,401); ROT=(136,401); RIGHT=(223,401); DOWN=(70,452); DROP=(202,452); PAUSE=(230,311); EXIT=(230,351)
S=lambda n:('shot',n)
sc=[('idle',10),S('start'),P(*ROT),('idle',2),S('rotated'),P(*LEFT),P(*LEFT),('idle',2),P(*DROP),('idle',3),S('dropped')]
for i in range(14):
    k=random.choice([LEFT,RIGHT,None]); 
    if k: sc+= [P(*k)]*random.randint(1,4)
    sc+=[P(*ROT)]*random.randint(0,3)+[P(*DROP),('idle',2)]
sc+=[S('after 14 drops'),P(*PAUSE),('idle',3),S('paused'),P(*PAUSE),('idle',2)]
sc+=[P(*DROP),('idle',1)]*30+[('idle',3),S('game over'),P(*DROP),('idle',4),S('new game'),P(*EXIT)]
e.call('TETRIS_Proc',(),sc,tmo=600)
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
png(T+'/o/tetris.png',w,h,bytes(o)); print([n for n,_ in sh])
print('score',e.var('s_score'),'lines',e.var('s_lines'),'over',e.var('s_over'))
