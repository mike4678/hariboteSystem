import json, io
p = r"C:\Users\Administrator\AppData\Local\Doubao\User Data\Default\.doubao\agent_mode\workspace\.sessions\38460944416579586\agents\m_0cwrxbHOTBb\system\trajectory.jsonl"
hits = []
def walk(o):
    if isinstance(o, str):
        if "win_w" in o and "struct TASK" in o:
            hits.append(o)
    elif isinstance(o, dict):
        for v in o.values(): walk(v)
    elif isinstance(o, list):
        for v in o: walk(v)
for line in io.open(p, encoding="utf-8", errors="replace"):
    line=line.strip()
    if not line: continue
    try: o=json.loads(line)
    except Exception: continue
    walk(o)
print("hits", len(hits))
for h in hits[:3]:
    print("---- len", len(h), h[:300].replace("\n","\\n"))
if hits:
    best=max(hits,key=len)
    io.open(r"E:\OSDev\myos\haribote\bootpack_recovered.txt","w",encoding="utf-8").write(best)
    print("saved", len(best))
