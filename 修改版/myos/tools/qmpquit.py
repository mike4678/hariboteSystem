import json, socket, sys
port = int(sys.argv[1]) if len(sys.argv) > 1 else 4507
s = socket.create_connection(('127.0.0.1', port), timeout=5)
f = s.makefile('rwb', buffering=0)
print(f.readline().decode().strip())
f.write(b'{"execute":"qmp_capabilities"}\n')
print(f.readline().decode().strip())
f.write(b'{"execute":"quit"}\n')
try:
    print(f.readline().decode().strip())
except Exception as e:
    print('quit sent', e)
s.close()
