import struct, os

# 1) UPDATE.PKG : 'MUPK' + count + [name[12] size[4] data]
files = [
    ("HOSTS.TXT", b"127.0.0.1 localhost\r\n10.0.2.2 gateway\r\n10.0.2.3 dns\r\n"),
    ("UPDATE.TXT", b"MyOS update package\r\nbuild 2026.12.19\r\n- pnp.c / ntp.c / assoc.c / pkg.c\r\n- sound: 16bit signed fix\r\n"),
]
out = bytearray(b"MUPK" + struct.pack("<I", len(files)))
for name, data in files:
    n = name.encode("ascii")[:12]
    n = n + b"\x00" * (12 - len(n))
    out += n + struct.pack("<I", len(data)) + data
open(r"E:\OSDev\myos\assets\UPDATE.PKG", "wb").write(bytes(out))
print("UPDATE.PKG", len(out))

# 2) FONT2.FNT : HZK16 反相（用来证明运行时换字库生效）
src = open(r"E:\OSDev\myos\assets\HZK16.FNT", "rb").read()
inv = bytes((b ^ 0xFF) for b in src)
open(r"E:\OSDev\myos\assets\FONT2.FNT", "wb").write(inv)
print("FONT2.FNT", len(inv))

# 3) U.TXT : GBK 文本（含生僻字，验证 HZK16 兜底字形）
txt = "鑫 犇 淼 焱 垚\r\nMyOS font / association test\r\n"
open(r"E:\OSDev\myos\assets\U.TXT", "wb").write(txt.encode("gbk"))
print("U.TXT", len(txt.encode("gbk")))
