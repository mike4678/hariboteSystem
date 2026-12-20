import io

p = r'E:\OSDev\myos\haribote\bootpack.c'
s = io.open(p, 'r', encoding='utf-8', errors='surrogateescape').read()

old = '\t\t\t\tif (s[0] != 0) {'
new = (
    '\t\t\t\tif (key_shift != 0) {\r\n'
    '\t\t\t\t\tstatic char *shsym = "!@#$%^&*()";\r\n'
    "\t\t\t\t\tif (s[0] == '0') { s[0] = shsym[9]; }\r\n"
    "\t\t\t\t\telse if ('1' <= s[0] && s[0] <= '9') { s[0] = shsym[s[0] - '1']; }\r\n"
    '\t\t\t\t}\r\n'
    '\t\t\t\tif (s[0] != 0) {'
)
assert s.count(old) >= 1, 'anchor'
s = s.replace(old, new, 1)
io.open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='\r\n').write(s)
print('shift digits ok')
