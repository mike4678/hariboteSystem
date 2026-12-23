d = open(r'E:\OSDev\myos\haribote\ui.c', 'rb').read()
pat = b"\t\t\t\tx = fifo32_get(&task->fifo);\r\n\t\t\t\ty = fifo32_get(&task->fifo);\r\n"
i = -1
while True:
    i = d.find(pat, i + 1)
    if i < 0:
        break
    print(i, repr(d[i - 200:i + 40]))
    print('---')
