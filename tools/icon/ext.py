import re,sys
from PIL import Image
s=open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'..','..','Src','analyzer','lcd','bitmaps','mainimg.h')).read()
i=s.index('{'); j=s.index('}',i)
b=bytes(int(x,16) for x in re.findall(r'0x([0-9A-Fa-f]{2})',s[i:j]))
open('mainimg.bmp','wb').write(b)
im=Image.open('mainimg.bmp'); print(im.mode, im.size, len(b), s[j:j+200].strip()[:120])
tw,th,g=87,58,6
def tile(r,c): x=10+c*(tw+g); y=g+r*(th+g); return im.crop((x-4,y-4,x+tw+4,y+th+4)).convert('RGB').resize(((tw+8)*5,(th+8)*5),Image.NEAREST)
out=Image.new('RGB',((tw+8)*5*3,(th+8)*5))
for k,(r,c) in enumerate([(3,1),(3,3),(3,4)]): out.paste(tile(r,c),(k*(tw+8)*5,0))
out.save('tiles.png')
