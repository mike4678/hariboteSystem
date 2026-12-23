import os

p = r'E:\OSDev\myos\tools\smoke.ps1'
s = open(p, 'rb').read()
old = b"' -hda \\\"' + $Img + '\\\" -boot c -vga std -display none'"
assert s.count(old) == 1, s.count(old)
new = b"' -hda ' + $Img + ' -boot c -vga std -display none'"
s = s.replace(old, new)
tmp = p + '.tmp'
open(tmp, 'wb').write(s)
os.replace(tmp, p)
print('ok')
