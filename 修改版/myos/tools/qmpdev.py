import json, socket, sys
port = int(sys.argv[1]) if len(sys.argv) > 1 else 4507
cmd = sys.argv[2] if len(sys.argv) > 2 else 'query-usb'
arg = sys.argv[3] if len(sys.argv) > 3 else None
s = socket.create_connection(('127.0.0.1', port), timeout=5)
f = s.makefile('rwb', buffering=0)
print(f.readline().decode().strip())
f.write(b'{"execute":"qmp_capabilities"}\n')
print(f.readline().decode().strip())
if cmd == 'device-del':
    req = {"execute": "device_del", "arguments": {"id": arg}}
elif cmd == 'device-add':
    req = {"execute": "device_add", "arguments": {"driver": "usb-kbd", "id": arg}}
else:
    req = {"execute": cmd}
f.write((json.dumps(req) + '\n').encode())
try:
    print(f.readline().decode().strip())
except Exception as e:
    print('sent', e)
s.close()
