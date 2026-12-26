from PIL import Image, ImageDraw, ImageFont
im=Image.open('mainimg.bmp'); rgb=im.convert('RGB'); px=rgb.load()
tw,th,g=87,58,6
X=lambda c:10+c*(tw+g); Y=lambda r:g+r*(th+g)
x0,y0=X(4),Y(3)
orig=[[sum(px[x,y])/3 for x in range(x0+4,x0+tw-4)] for y in range(y0+44,y0+55)]
best=[]
for fn in ('DejaVuSans-Bold','DejaVuSansCondensed-Bold','verdanab','arialbd','tahomabd','segoeuib','calibrib'):
    for sz in range(7,13):
        f=ImageFont.truetype('C:/Windows/Fonts/%s.ttf'%fn, sz)
        for dx in range(-2,3):
          for dy in range(-3,4):
            m=Image.new('L',(tw,th),0); d=ImageDraw.Draw(m)
            w=d.textlength('CONFIG',font=f); 
            d.text(((tw-w)/2+dx, 46+dy), 'CONFIG', font=f, fill=255, anchor='lt')
            mp=m.load()
            err=sum(abs(orig[j][i]-mp[i+4,j+44]*0.9) for j in range(11) for i in range(tw-8))
            best.append((err,fn,sz,dx,dy))
best.sort(); print(best[:6])
