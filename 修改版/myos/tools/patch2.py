#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v2.2 cosmetic patch: CN window title, CN uptime, smoother wallpaper."""
import io
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HB = os.path.join(ROOT, "haribote")


def read(p):
    with io.open(p, "r", encoding="latin-1", newline="") as f:
        return f.read().replace("\r\n", "\n")


def write(p, s):
    tmp = p + ".tmp"
    with io.open(tmp, "w", encoding="latin-1", newline="\n") as f:
        f.write(s)
    os.replace(tmp, p)


fails = []

# ---- bootpack.c ----
p = os.path.join(HB, "bootpack.c")
s = read(p)

# 1) console window title
s = s.replace('make_window8(buf, 480, 240, "console", 0);',
              'make_window8(buf, 480, 240, L_WIN_CONS, 0);')

# 2) uptime string in Chinese
old_clock = """	s[0] = 'M'; s[1] = 'y'; s[2] = 'O'; s[3] = 'S'; s[4] = ' ';
	s[5] = '2'; s[6] = '.'; s[7] = '0'; s[8] = ' '; s[9] = ' ';
	s[10] = 'u'; s[11] = 'p'; s[12] = ' ';
	s[13] = '0' + uptime_10 / 600 % 10;
	s[14] = '0' + uptime_10 / 60 % 10;
	s[15] = ':';
	s[16] = '0' + uptime_10 / 10 % 6;
	s[17] = '0' + uptime_10 % 10;
	s[18] = 0;
	putfonts8_asc(buf, w, w - 19 * 8 - 10, y0 + 9, COL8_c6c6c6, s);"""
new_clock = """	{
		char *pre = "MyOS 2.0 " L_UP " ";
		i = 0;
		while (pre[i] != 0) {
			s[i] = pre[i];
			i++;
		}
		s[i + 0] = '0' + uptime_10 / 600 % 10;
		s[i + 1] = '0' + uptime_10 / 60 % 10;
		s[i + 2] = ':';
		s[i + 3] = '0' + uptime_10 / 10 % 6;
		s[i + 4] = '0' + uptime_10 % 10;
		s[i + 5] = 0;
		putcn8_asc(buf, w, w - cn_strwidth(s) - 14, y0 + 6, COL8_c6c6c6, s);
	}"""
if old_clock in s:
    s = s.replace(old_clock, new_clock, 1)
else:
    fails.append("clock block")

# 3) wallpaper: dithered gradient, no logo squares
old_desk_start = s.find("void desktop_draw(void)")
old_desk_end = s.find("void taskbar_draw(void)")
if old_desk_start < 0 or old_desk_end < 0:
    fails.append("desktop_draw span")
else:
    new_desk = """void desktop_draw(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *buf = sht_back_g->buf;
	int w = binfo->scrnx, h = binfo->scrny;
	int x, y, f, base, frac, lv, c, g;
	static unsigned char bayer[16] = {
		0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
	};

	for (y = 0; y < h; y++) {
		f = (h - 1 - y) * 4 * 256 / ((h > 1) ? (h - 1) : 1);
		base = f >> 8;
		frac = (f >> 4) & 15;
		for (x = 0; x < w; x++) {
			lv = base;
			if (bayer[((y & 3) << 2) + (x & 3)] < frac && lv < 4) {
				lv++;
			}
			g = (lv >= 3) ? 1 : 0;
			c = RGB6(0, g, 5 - lv);
			buf[y * w + x] = c;
		}
	}
	putfonts8_asc(buf, w, w - 20 - cn_strwidth("MyOS 2.0"),
		h - TASKBAR_H - 24, RGB6(0, 2, 4), "MyOS 2.0");
	return;
}

"""
    s = s[:old_desk_start] + new_desk + s[old_desk_end:]

write(p, s)

print("fails:", fails)

