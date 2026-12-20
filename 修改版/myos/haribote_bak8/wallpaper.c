/* wallpaper.c : 自定义壁纸（BMP 24/32 位 + JPEG），等比铺到桌面 */
#include "bootpack.h"

extern int g_boot_mode;

/* 0 成功；-1 读不到；-2 格式不支持 */
int wall_load_bmp(char *name)
{
	unsigned char *p;
	int sz = 0, w = 0, h = 0, rc;
	int sw, sh;

	dbg_str("WB:in ");
	dbg_str(name);
	dbg_str("\r\n");
	p = f32_readname(name, &sz);
	if (p == 0) {
		return -1;
	}
	sw = ((struct BOOTINFO *) ADR_BOOTINFO)->scrnx;
	sh = ((struct BOOTINFO *) ADR_BOOTINFO)->scrny;

	if (g_boot_mode == 1 || g_boot_mode == 2) {
		rc = -2;
	} else if (p[0] == 'B' && p[1] == 'M') {
		boxfill8(sht_back_g->buf, sw, COL8_000000, 0, 0, sw - 1, sh - 1);
		dbg_str("WB:bmp start\r\n");
		rc = bmp_draw(p, sz, sht_back_g->buf, sw, 0, 0, sw, sh - 28, &w, &h);
		dbg_str("WB:bmp done rc=");
		dbg_dec(rc);
		dbg_str("\r\n");
	} else if (p[0] == 0xff && p[1] == 0xd8) {
		boxfill8(sht_back_g->buf, sw, COL8_000000, 0, 0, sw - 1, sh - 1);
		rc = jpg_draw(p, sz, sht_back_g->buf, sw, 0, 0, sw, sh - 28, &w, &h);
	} else {
		rc = -2;
	}

	memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (int) p, (sz + 4095) & ~4095);
	return rc;
}

/* 应用壁纸：默认读根目录 WALL.BMP，失败再试 WALL.JPG */
void wall_apply(int repaint)
{
	int rc;

	rc = wall_load_bmp("WALL.BMP");
	if (rc != 0) {
		rc = wall_load_bmp("WALL.JPG");
	}
	if (rc == 0) {
		g_wall = 4;
		if (repaint != 0) {
			desktop_refresh_all();
		}
	}
	return;
}
