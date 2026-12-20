import json, socket, sys, time

port = int(sys.argv[1])
qmp = socket.create_connection(('127.0.0.1', port), timeout=20)
f = qmp.makefile('rwb')

def recv():
    while True:
        line = f.readline()
        if not line:
            return None
        obj = json.loads(line.decode())
        if 'event' in obj:
            continue
        return obj

def cmd(name, **kw):
    d = {'execute': name}
    if kw:
        d['arguments'] = kw
    f.write((json.dumps(d) + '\n').encode())
    f.flush()
    return recv()

recv()
cmd('qmp_capabilities')
time.sleep(1)

def key(seq, out):
    cmd('send-key', keys=[{'type': 'qcode', 'data': k} for k in seq])
    time.sleep(1.2)
    cmd('screendump', filename=out)
    time.sleep(1.0)

key(['meta_l'], r'E:\OSDev\myos\shots\win.ppm')
key(['meta_l'], None) if False else None
time.sleep(0.5)
cmd('send-key', keys=[{'type': 'qcode', 'data': 'meta_l'}])
time.sleep(1.0)
key(['ctrl', 'alt', 'delete'], r'E:\OSDev\myos\shots\cad.ppm')
print('keys done')
