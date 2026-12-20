p = r'E:\OSDev\myos\tools\mkdisk.py'
s = open(p, encoding='utf-8').read()
add = [
    ("FILE2.FNT", "assets/FONT2.FNT"),
    ("U.TXT", "assets/U.TXT"),
    ("UPDATE.PKG", "assets/UPDATE.PKG"),
]
lines = s.split('\n')
out = []
done = False
for ln in lines:
    out.append(ln)
    if (not done) and 'assets/TEST.WAV' in ln:
        for name, path in add:
            out.append('    ("%s", "%s"),' % (name, path))
        done = True
assert done
open(p, 'w', encoding='utf-8').write('\n'.join(out))
print('ok')
