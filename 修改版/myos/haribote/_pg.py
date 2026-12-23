import os

p = r'E:\OSDev\myos\haribote\ahci.c'
s = open(p, 'rb').read()
old = b'static unsigned int ah_drv_gen(void)\n{\n\treturn ah_gen;\n}'
new = (b'/* The generation counter is what iso_sync() compares to decide whether the\n'
       b' * mounted volume is still the disc that is in the drive, so it must poll the\n'
       b' * drive: a swapped disc has to be noticed on the very first refresh, before\n'
       b' * the stale root directory of the previous volume is used again. */\n'
       b'static unsigned int ah_drv_gen(void)\n{\n'
       b'\tif (ah_ok != 0 && ah_cd_port >= 0) {\n'
       b'\t\tah_media_check();\n'
       b'\t}\n'
       b'\treturn ah_gen;\n}')
assert s.count(old) == 1, s.count(old)
s = s.replace(old, new)
open(p + '.tmp', 'wb').write(s)
os.replace(p + '.tmp', p)
print('ok')
