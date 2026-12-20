import struct, sys
p = r'E:\OSDev\myos\snd.wav'
d = open(p, 'rb').read()
print('size', len(d))
print('head', d[:48])
# try find 'data' chunk
for rate, ch in ((44100, 2), (22050, 1), (44100, 1), (22050, 2), (48000, 2)):
    n = len(d) // 2
    vals = struct.unpack('<%dh' % n, d[:n * 2])
    peak = max(abs(v) for v in vals)
    rms = (sum(v * v for v in vals) / n) ** 0.5
    print(rate, ch, 'peak', peak, 'rms', round(rms, 1))
