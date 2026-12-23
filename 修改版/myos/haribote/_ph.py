import os

p = r'E:\OSDev\myos\haribote\atapi.c'
s = open(p, 'rb').read()
old = b'unsigned int atapi_media_gen(void)\n{\n\treturn at_gen;\n}'
new = (b'int atapi_media_check(void);\n\n'
       b'/* poll the drive so a swap is seen at the first refresh, not the second */\n'
       b'unsigned int atapi_media_gen(void)\n{\n'
       b'\tif (at_ok != 0) {\n'
       b'\t\tatapi_media_check();\n'
       b'\t}\n'
       b'\treturn at_gen;\n}')
assert s.count(old) == 1, s.count(old)
s = s.replace(old, new)
open(p + '.tmp', 'wb').write(s)
os.replace(p + '.tmp', p)
print('ok')
