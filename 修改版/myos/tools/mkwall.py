import struct, math
W,H=1024,768
row=(W*3+3)//4*4
pad=row-W*3
px=bytearray()
for y in range(H-1,-1,-1):
    t=y/(H-1)
    for x in range(W):
        # 天空渐变：上深蓝下浅蓝 + 柔和光斑
        r=int(20+70*(1-t)+30*math.sin(x/120.0))
        g=int(60+110*(1-t)+20*math.cos(y/90.0))
        b=int(120+120*(1-t))
        r=max(0,min(255,r)); g=max(0,min(255,g)); b=max(0,min(255,b))
        px += bytes((b,g,r))
    px += b'\x00'*pad
off=54
hdr=b'BM'+struct.pack('<IHHI',off+len(px),0,0,off)
info=struct.pack('<IiiHHIIiiII',40,W,H,1,24,0,len(px),2835,2835,0,0)
open(r'E:\OSDev\myos\assets\WALL.BMP','wb').write(hdr+info+px)
print('WALL.BMP', off+len(px))
