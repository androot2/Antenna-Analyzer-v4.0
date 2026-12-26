from PIL import Image, ImageDraw, ImageFont
im=Image.open('mainimg.bmp'); rgb=im.convert('RGB')
tw,th,g=87,58,6
X=lambda c:10+c*(tw+g); Y=lambda r:g+r*(th+g)
x0,y0=X(4),Y(3)
# label box: rows below separator line
px=rgb.load()
for yy in range(y0+38,y0+th):
    print(yy-y0, ''.join('#' if sum(px[x,yy])>400 else ('+' if sum(px[x,yy])>150 else '.') for x in range(x0,x0+tw)))
