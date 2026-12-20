import json, socket, sys, time

port = int(sys.argv[1])
out = sys.argv[2]
q = socket.create_connection(('127.0.0.1', port), timeout=20)
f = q.makefile('rwb')


def recv():
    while True:
        line = f.readline()
        if not line:
            return None
        o = json.loads(line.decode())
        if 'event' in o:
            continue
        return o


def cmd(n, **kw):
    d = {'execute': n}
    if kw:
        d['arguments'] = kw
    f.write((json.dumps(d) + '\n').encode())
    f.flush()
    recv()


recv()
cmd('qmp_capabilities')
time.sleep(0.5)
# shift+1 -> '!'
cmd('send-key', keys=[{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': '1'}])
time.sleep(0.8)
# shift+3 -> '#'
cmd('send-key', keys=[{'type': 'qcode', 'data': 'shift'}, {'type': 'qcode', 'data': '3'}])
time.sleep(0.8)
cmd('screendump', filename=out)
time.sleep(1.0)
print('shift keys sent')
