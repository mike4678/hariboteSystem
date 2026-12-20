import socket, json, time, sys
port=int(sys.argv[1]); keys=sys.argv[2]
s=socket.create_connection(('127.0.0.1',port),5); f=s.makefile('rwb'); f.readline()
f.write(b'{"execute":"qmp_capabilities"}\n'); f.flush(); f.readline()
for k in keys.split():
    msg={"execute":"human-monitor-command","arguments":{"command-line":"sendkey "+k}}
    f.write((json.dumps(msg)+'\n').encode()); f.flush(); print(f.readline()[:60])
    time.sleep(0.12)
