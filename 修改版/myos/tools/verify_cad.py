import json, socket, sys, time

port = int(sys.argv[1])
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
    return recv()


recv()
cmd('qmp_capabilities')
time.sleep(0.5)


def tap(keys, hold=80):
    r = cmd('send-key', keys=[{'type': 'qcode', 'data': k} for k in keys], **{'hold-time': hold})
    return r


# Ctrl+Alt+Del，带 hold-time，确保按下后抬起
tap(['ctrl', 'alt', 'delete'], 120)
time.sleep(1.5)
cmd('screendump', filename=sys.argv[2])
time.sleep(0.8)
print('cad sent')
