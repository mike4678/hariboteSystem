import socket, struct, time, sys

port = int(sys.argv[1]) if len(sys.argv) > 1 else 123
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(('0.0.0.0', port))
print('ntp server on', port, flush=True)
while True:
    data, addr = s.recvfrom(512)
    if len(data) < 48:
        continue
    # NTP 秒 = unix + 2208988800
    now = time.time() + 2208988800
    sec = int(now)
    frac = int((now - sec) * (2 ** 32))
    pkt = bytearray(48)
    pkt[0] = 0x24          # LI=0 VN=4 Mode=4(server)
    pkt[1] = 1             # stratum 1
    pkt[2] = 4
    pkt[3] = 0xEC
    pkt[12:16] = b'LOCL'
    pkt[16:20] = data[40:44]
    pkt[24:32] = struct.pack('>II', sec, frac)   # originate
    pkt[32:40] = struct.pack('>II', sec, frac)   # receive
    pkt[40:48] = struct.pack('>II', sec, frac)   # transmit
    s.sendto(bytes(pkt), addr)
    print('reply to', addr, time.strftime('%Y-%m-%d %H:%M:%S'), flush=True)
