import socket, json, time, sys
port=int(sys.argv[1]); qcode=sys.argv[2]
s=socket.create_connection(('127.0.0.1',port),5)
f=s.makefile('rwb')
f.readline()
f.write(b'{"execute":"qmp_capabilities"}\n'); f.flush(); f.readline()
for act in ('key-down','key-up'):
    msg={"execute":"input-send-event","arguments":{"events":[{"type":"key","data":{"down":act=='key-down',"key":{"type":"qcode","data":qcode}}}]}}
    f.write((json.dumps(msg)+'\n').encode()); f.flush(); f.readline()
    time.sleep(0.05)
print("sent", qcode)
