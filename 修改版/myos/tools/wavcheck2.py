import collections, struct
p = r'E:\OSDev\myos\snd.wav'
d = open(p, 'rb').read()
i = d.find(b'data')
body = d[i + 8:]
print('datalen', len(body))
print('first 64', body[:64].hex(' '))
c = collections.Counter(body)
print('distinct bytes', len(c), c.most_common(6))
