import io

p = r'E:\OSDev\myos\haribote\ui.c'
s = io.open(p, 'r', encoding='utf-8').read()

s = s.replace('\tint mx, x1, x2, x3, x4, x5, xsz, xtp;',
              '\tint mx, x1, x2, x3, x4, x5, xsz, xtp, LX;', 1)
s = s.replace('\txsz = W - 176;', '\tLX = 112;\r\n\txsz = W - 176;', 1)

# 列表区域整体右移，给左侧驱动器栏让位
s = s.replace('boxfill8(sht->buf, W, COL8_ffffff, 8, FM_TOP - 2, W - 9, st_y - 4);',
              'boxfill8(sht->buf, W, COL8_ffffff, LX, FM_TOP - 2, W - 9, st_y - 4);', 1)
s = s.replace('boxfill8(sht->buf, W, bg, 8, y, W - 9, y + 15);',
              'boxfill8(sht->buf, W, bg, LX, y, W - 9, y + 15);', 1)
s = s.replace('fm_icon(sht->buf, W, 14, y, e.attr, e.name);',
              'fm_icon(sht->buf, W, LX + 6, y, e.attr, e.name);', 1)
s = s.replace('putfonts8_asc(sht->buf, W, 36, y, fg, nm);',
              'putfonts8_asc(sht->buf, W, LX + 28, y, fg, nm);', 1)
s = s.replace('boxfill8(sht->buf, W, COL8_c6c6c6, 8, FM_HD_Y, W - 9, FM_HD_Y + 17);',
              'boxfill8(sht->buf, W, COL8_c6c6c6, LX, FM_HD_Y, W - 9, FM_HD_Y + 17);', 1)
s = s.replace('boxfill8(sht->buf, W, COL8_ffffff, 8, FM_HD_Y, W - 9, FM_HD_Y);',
              'boxfill8(sht->buf, W, COL8_ffffff, LX, FM_HD_Y, W - 9, FM_HD_Y);', 1)
s = s.replace('boxfill8(sht->buf, W, COL8_848484, 8, FM_HD_Y + 17, W - 9, FM_HD_Y + 17);',
              'boxfill8(sht->buf, W, COL8_848484, LX, FM_HD_Y + 17, W - 9, FM_HD_Y + 17);', 1)
s = s.replace('fm_text(sht, 36, FM_HD_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_NAME);',
              'fm_text(sht, LX + 28, FM_HD_Y + 1, COL8_000000, COL8_c6c6c6, L_FM_NAME);', 1)

pane = r'''	/* 左侧驱动器栏 */
	{
		int dy0, di, dn, dw;
		char dl[4], dt[32];

		dy0 = FM_TOP - 2;
		boxfill8(sht->buf, W, COL8_dddddd, 8, dy0, LX - 6, st_y - 4);
		boxfill8(sht->buf, W, COL8_a0a0a0, 8, dy0, LX - 6, dy0 + 16);
		fm_text(sht, 14, dy0 + 1, COL8_000000, COL8_a0a0a0, "DRIVES");
		dn = part_count();
		for (di = 0; di < dn; di++) {
			int ry = dy0 + 22 + di * 18;
			if (ry + 16 > st_y - 6) {
				break;
			}
			drv_letter(di, dl);
			boxfill8(sht->buf, W, COL8_ffffff, 12, ry, LX - 10, ry + 15);
			boxfill8(sht->buf, W, COL8_808080, 12, ry + 15, LX - 10, ry + 15);
			fm_icon(sht->buf, W, 14, ry, 0x10, "DRV");
			dt[0] = dl[0];
			dt[1] = ':';
			dt[2] = ' ';
			dt[3] = 0;
			dw = 0;
			{
				char *tn = part_typename(part_get(di)->type);
				while (tn[dw] != 0 && dw < 12) {
					dt[3 + dw] = tn[dw];
					dw++;
				}
			}
			dt[3 + dw] = 0;
			putfonts8_asc(sht->buf, W, 34, ry, COL8_000000, dt);
		}
	}

'''
anchor = '\t/* 列头 */\r\n'
assert anchor in s, 'anchor'
s = s.replace(anchor, pane + anchor, 1)
io.open(p, 'w', encoding='utf-8', newline='\r\n').write(s)
print('pane ok')
