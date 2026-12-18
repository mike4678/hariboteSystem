import sys, re
p = r'E:\OSDev\myos\myos.img'
d = open(p, 'rb').read()
# 找 USERS.DAT 的目录项，再顺着找内容不易；这里直接找明文行
idx = 0
found = 0
while True:
    i = d.find(b'Administrator', idx)
    if i < 0:
        break
    idx = i + 1
    seg = d[max(0, i - 40):i + 120]
    print('OFFSET', i)
    print(repr(seg))
    found += 1
print('HITS', found)
# 打印 USERS.DAT 文件名位置
j = d.find(b'USERS   DAT')
print('USERS.DAT dirent at', j)
