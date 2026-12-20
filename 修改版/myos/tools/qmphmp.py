import socket, json, sys

port = int(sys.argv[1])
cmd = sys.argv[2] if len(sys.argv) > 2 else 'info registers'
s = socket.create_connection(('127.0.0.1', port), 5)
f = s.makefile('rwb')
f.readline()
f.write(b'{"execute":"qmp_capabilities"}\n'); f.flush(); f.readline()
m = {'execute': 'human-monitor-command', 'arguments': {'command-line': cmd}}
f.write((json.dumps(m) + '\n').encode()); f.flush()
r = json.loads(f.readline())
print(r.get('return', r))
