import socket, time, os, sys
from PIL import Image

port = 5562
pref = sys.argv[1] if len(sys.argv) > 1 else "64cur"
s = socket.create_connection(("127.0.0.1", port), timeout=10)
f = s.makefile("rwb", buffering=0)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "shots", pref + ".ppm")
f.write(("screendump " + os.path.abspath(out) + "\n").encode())
time.sleep(1.3)
if os.path.exists(out):
    Image.open(out).save(out[:-4] + ".png")
    print("saved", out[:-4] + ".png")
else:
    print("no dump")
s.close()
