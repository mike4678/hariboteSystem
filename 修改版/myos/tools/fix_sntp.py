p = r'E:\OSDev\myos\haribote\net.c'
b = open(p, 'rb').read()
old = b'\t} else if (sport == 123 || dport == 123) {\t\t/* SNTP */\n'
new = b'\t} else if (dport == 12345 || sport == 123) {\t\t/* SNTP */\n'
assert old in b, 'anchor'
b = b.replace(old, new, 1)
open(p, 'wb').write(b)
print('sntp dispatch fixed')
