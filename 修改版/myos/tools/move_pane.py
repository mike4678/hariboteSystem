import io

p = r'E:\OSDev\myos\haribote\ui.c'
s = io.open(p, 'r', encoding='utf-8').read()

start = s.find('\t/* left drive pane */')
end = s.find('/* 列头 */')
assert start > 0 and end > start, 'block'

ls_next = s.find('\n', end)
block = s[start:ls_next + 1]
s = s[:start] + s[ls_next + 1:]

anchor = '\tsheet_refresh(sht, 3, 22, W - 3, H - 3);'
k = s.find(anchor)
assert k > 0, 'refresh anchor'
s = s[:k] + block + s[k:]

# 驱动器栏画在最上层：卡片改成浅蓝高亮，文字黑色
s = s.replace('boxfill8(sht->buf, W, COL8_c6c6c6, 8, dy0, LX - 6, st_y - 4);',
              'boxfill8(sht->buf, W, COL8_ffffff, 8, dy0, LX - 6, st_y - 4);\n\t\tboxfill8(sht->buf, W, COL8_848484, LX - 7, dy0, LX - 6, st_y - 4);', 1)
io.open(p, 'w', encoding='utf-8', newline='\n').write(s)
print('moved')
