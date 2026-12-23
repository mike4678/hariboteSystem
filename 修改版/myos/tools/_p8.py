import os

p = r'E:\OSDev\myos\tools\smoke.ps1'
s = open(p, 'rb').read()

a = b'    [string]$Machine = '
i = s.index(a)
ins = b"    [string]$Img = 'E:\\OSDev\\myos\\myos.img',   # disk image under test\r\n"
s = s[:i] + ins + s[i:]

old = b"' -hda E:\\OSDev\\myos\\myos.img -boot c -vga std -display none'"
assert s.count(old) == 1, s.count(old)
new = b"' -hda \\\"' + $Img + '\\\" -boot c -vga std -display none'"
s = s.replace(old, new)

tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')
