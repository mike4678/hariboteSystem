# -*- coding: utf-8 -*-
import io, os
R = r"E:\OSDev\myos\haribote"
for n in os.listdir(R):
    if not n.endswith(".c") and not n.endswith(".h"):
        continue
    p = os.path.join(R, n)
    with io.open(p, "rb") as f:
        b = f.read()
    if b"\r?" in b:
        b2 = b.replace(b"\r?\n", b"\r\n").replace(b"\r?", b"\r")
        with io.open(p, "wb") as f:
            f.write(b2)
        print("fixed", n, b.count(b"\r?"))
print("done")
