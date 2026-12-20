import math, struct, wave

def tone(path, freq, secs, rate=22050, vol=0.35):
    w = wave.open(path, 'wb')
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    n = int(rate * secs)
    frames = bytearray()
    for i in range(n):
        env = 1.0
        if i < rate // 50:
            env = i / (rate // 50)
        if i > n - rate // 20:
            env = max(0.0, (n - i) / (rate // 20))
        v = int(32767 * vol * env * math.sin(2 * math.pi * freq * i / rate))
        frames += struct.pack('<h', v)
    w.writeframes(bytes(frames))
    w.close()

tone(r'E:\OSDev\myos\assets\TEST.WAV', 660, 1.2)
print('ok')
