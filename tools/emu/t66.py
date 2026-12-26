# Gallery of the button icons (normal, pressed/primary, too narrow -> text only)
from emu import *
import os, struct; T=os.path.dirname(os.path.abspath(__file__))
e=Emu(); e.init(0)
L=["EXIT","BACK","CANCEL","OK","SAVE","SNAP","FREQ","SCAN","STOP","STOP TX","AUTO","MENU","DELETE","CLEAR","DEL",
   "MUTE","ZOOM +","ZOOM -","UP","DOWN","PREV","NEXT","CAL","CONFIG","GROUPS","POWER","GRAPH","SCALE","SHOW","MODE",
   "TYPE","Calibrate full","AM","HAM"]
buf=e.sym['scanBuf']  # scratch memory
e.call('LCD_FillAll',(0xFF0E1116,),quiet=1)
for i,t in enumerate(L):
    c,r=i%4,i//4
    a=buf+i*64; s=a+16
    x,y=4+c*119,4+r*30
    e.u.mem_write(a,struct.pack('<4i',x,y,x+117,y+29)); e.u.mem_write(s,t.encode()+b'\0')
    e.call('UI_AreaButton',(a,s,1 if i%7==3 else 0),quiet=1)
# narrow button: text only
a=buf+40*64; s=a+16; e.u.mem_write(a,struct.pack('<4i',4,264-30,54,264)); e.u.mem_write(s,b'SAVE\0')
e.call('UI_AreaButton',(a,s,0),quiet=1)
e.call('LCD_Present',(),quiet=1); e.shot('icons')
e.sheet(T+'/o/t66.png',1)
# 3x zoom of the left half for a close look at the icons
d=e.img(); Z=3; X1,Y1=0,0; WW,HH=240,272  # X1=240: right half
o=bytearray()
for y in range(HH*Z):
    row=bytearray()
    for x in range(WW):
        p=((Y1+y//Z)*480+X1+x)*3; row+=d[p:p+3]*Z
    o+=row
png(T+'/o/t66z.png',WW*Z,HH*Z,bytes(o))
