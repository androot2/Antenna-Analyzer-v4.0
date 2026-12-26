from emu import *
e=Emu(); e.init(0)
# widths of the crawl lines in FONT_FRANBIG (1)
tab=e.sym['s_crawl']; n=e.size['s_crawl']//4
for i in range(n):
    a=e.r32(tab+4*i); w=e.call('FONT_GetStrPixelWidth',(1,a),quiet=True)
    s=bytes(e.u.mem_read(a,80)).split(b'\0')[0]
    print('%4d %s %s'%(w, 'TOO WIDE' if w>470 else '        ', s.decode('utf-8','replace')))
