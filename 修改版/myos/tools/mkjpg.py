from PIL import Image, ImageDraw
import os

out = r'E:\OSDev\myos\assets'

# 查看器测试图：彩色渐变 + 可识别的几何图形
w, h = 800, 600
im = Image.new('RGB', (w, h))
d = ImageDraw.Draw(im)
for y in range(h):
    for x in range(0, w, 4):
        r = int(255 * x / w)
        g = int(255 * (1 - y / h))
        b = int(255 * (0.5 + 0.5 * (x / w)))
        d.rectangle([x, y, x + 3, y], fill=(r, g, b))
d.rectangle([60, 60, 300, 260], fill=(230, 40, 40))
d.ellipse([340, 60, 560, 260], fill=(40, 200, 90))
d.polygon([(620, 260), (740, 60), (780, 260)], fill=(250, 220, 40))
d.rectangle([60, 340, 740, 540], outline=(255, 255, 255), width=6)
for i in range(8):
    d.rectangle([80 + i * 80, 360, 140 + i * 80, 520], fill=(20 + i * 25, 60, 200 - i * 22))
im.save(os.path.join(out, 'TEST.JPG'), 'JPEG', quality=82)

# 壁纸测试图：天空 + 地平线
w2, h2 = 1024, 768
im2 = Image.new('RGB', (w2, h2))
d2 = ImageDraw.Draw(im2)
for y in range(h2):
    t = y / h2
    if y < h2 * 0.62:
        c = (int(30 + 90 * t), int(90 + 120 * t), int(200 - 40 * t))
    else:
        c = (int(40 + 30 * t), int(120 - 40 * t), int(60 + 20 * t))
    d2.rectangle([0, y, w2, y], fill=c)
d2.ellipse([700, 90, 880, 270], fill=(255, 240, 180))
for i in range(6):
    d2.ellipse([80 + i * 150, 420 + (i % 3) * 40, 260 + i * 150, 500 + (i % 3) * 40], fill=(230, 235, 240))
im2.save(os.path.join(out, 'WALL1.JPG'), 'JPEG', quality=80)

for f in ('TEST.JPG', 'WALL1.JPG'):
    p = os.path.join(out, f)
    print(f, os.path.getsize(p))
