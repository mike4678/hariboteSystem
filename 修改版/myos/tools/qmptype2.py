import socket, json, time, sys

# 逐字符用 input-send-event 打键（比 HMP sendkey 可靠）
# 用法: python qmptype2.py <port> "text"
port = int(sys.argv[1])
text = sys.argv[2]

MAP = {
    ' ': 'spc', '.': 'dot', ',': 'comma', '/': 'slash', '\\': 'backslash',
    '-': 'minus', '=': 'equal', ';': 'semicolon', "'": 'apostrophe',
    '[': 'bracket_left', ']': 'bracket_right', '\r': 'ret', '\n': 'ret',
    '\t': 'tab', ':': 'semicolon', '"': 'apostrophe', '_': 'minus',
}

s = socket.create_connection(('127.0.0.1', port), 5)
f = s.makefile('rwb')
f.readline()
f.write(b'{"execute":"qmp_capabilities"}\n'); f.flush(); f.readline()


def send(key, down, shift=False):
    evs = []
    if shift:
        evs.append({"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "shift"}}})
    evs.append({"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": key}}})
    if shift:
        evs.append({"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": "shift"}}})
    msg = {"execute": "input-send-event", "arguments": {"events": evs}}
    f.write((json.dumps(msg) + '\n').encode()); f.flush(); f.readline()


for ch in text:
    shift = False
    if ch in '?:<>|_+"':
        shift = True
    key = MAP.get(ch, ch)
    if ch.isupper():
        key = ch.lower()
        shift = True
    send(key, True, shift)
    time.sleep(0.05)
    send(key, False, shift)
    time.sleep(0.06)

print("typed", repr(text))
