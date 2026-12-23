import os
os.chdir(r'E:\OSDev\myos\haribote')
for f in ['about.c', 'bootpack.c', 'ui2.c']:
    raw = open(f, 'rb').read()
    n1 = raw.count(b'"Alpha 1.75"')
    n2 = raw.count(b'"Alpha 1.78"')
    raw = raw.replace(b'"Alpha 1.75"', b'"Alpha 1.79"').replace(b'"Alpha 1.78"', b'"Alpha 1.79"')
    tmp = f + '.tmp'
    open(tmp, 'wb').write(raw)
    os.replace(tmp, f)
    print(f, n1, n2)
