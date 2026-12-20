import json, socket, sys, time

port = int(sys.argv[1])
x = int(sys.argv[2])
y = int(sys.argv[3])
sw = int(sys.argv[4]) if len(sys.argv) > 4 else 1024
sh = int(sys.argv[5]) if len(sys.argv) > 5 else 768

ax = int(x * 32767 / (sw - 1))
ay = int(y * 32767 / (sh - 1))

s = socket.create_connection(('127.0.0.1', port), 5)
f = s.makefile('rwb')
f.readline()
f.write(b'{"execute":"qmp_capabilities"}\n')
f.flush()
f.readline()

def send(ev):
    cmd = {"execute": "input-send-event", "arguments": {"events": ev}}
    f.write((json.dumps(cmd) + '\n').encode())
    f.flush()
    f.readline()

send([{"type": "abs", "data": {"axis": "x", "value": ax}}])
send([{"type": "abs", "data": {"axis": "y", "value": ay}}])
time.sleep(0.15)
send([{"type": "btn", "data": {"down": True, "button": "left"}}])
time.sleep(0.08)
send([{"type": "btn", "data": {"down": False, "button": "left"}}])
s.close()
print('clicked', x, y)
