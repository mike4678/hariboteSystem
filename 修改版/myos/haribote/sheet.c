/* �}�E�X��E�B���h�E�̏d�ˍ��킹���� */

#include "bootpack.h"

#define SHEET_USE		1

struct SHTCTL *shtctl_init(struct MEMMAN *memman, unsigned char *vram, int xsize, int ysize)
{
	struct SHTCTL *ctl;
	int i;
	ctl = (struct SHTCTL *) memman_alloc_4k(memman, sizeof (struct SHTCTL));
	if (ctl == 0) {
		goto err;
	}
	ctl->map = (unsigned char *) memman_alloc_4k(memman, xsize * ysize);
	if (ctl->map == 0) {
		memman_free_4k(memman, (int) ctl, sizeof (struct SHTCTL));
		goto err;
	}
	ctl->vram = vram;
	ctl->xsize = xsize;
	ctl->ysize = ysize;
	ctl->top = -1; /* �V�[�g�͈ꖇ���Ȃ� */
	for (i = 0; i < MAX_SHEETS; i++) {
		ctl->sheets0[i].flags = 0; /* ���g�p�}�[�N */
		ctl->sheets0[i].ctl = ctl; /* �������L�^ */
	}
err:
	return ctl;
}

struct SHEET *sheet_alloc(struct SHTCTL *ctl)
{
	struct SHEET *sht;
	int i;
	for (i = 0; i < MAX_SHEETS; i++) {
		if (ctl->sheets0[i].flags == 0) {
			sht = &ctl->sheets0[i];
			sht->flags = SHEET_USE; /* �g�p���}�[�N */
			sht->height = -1; /* ��\���� */
			sht->task = 0;
			sht->title[0] = 0;
			sht->norm_w = 0;
			sht->norm_h = 0;
			sht->norm_x = 0;
			sht->norm_y = 0;
			sht->maxed = 0;
			sht->sid = -1;
			sht->flags |= 0;	/* �����ŕ���@�\���g��Ȃ� */
			return sht;
		}
	}
	return 0;	/* �S�ẴV�[�g���g�p�������� */
}

void sheet_setbuf(struct SHEET *sht, unsigned char *buf, int xsize, int ysize, int col_inv)
{
	sht->buf = buf;
	sht->bxsize = xsize;
	sht->bysize = ysize;
	sht->col_inv = col_inv;
	dwm_sheet_bind(sht);		/* 登记为 DWM 表面（dwm 未启用时 sid=-1，走本地绘制） */
	return;
}

void sheet_refreshmap(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0)
{
	int h, bx, by, vx, vy, bx0, by0, bx1, by1, sid;

	/* DWM 启用时合成在 dwm.exe 内完成，内核不再维护像素归属图 */
	if (dwm_active()) {
		return;
	}
	unsigned char *map = ctl->map;
	unsigned int *buf, cinv;
	struct SHEET *sht;
	if (vx0 < 0) { vx0 = 0; }
	if (vy0 < 0) { vy0 = 0; }
	if (vx1 > ctl->xsize) { vx1 = ctl->xsize; }
	if (vy1 > ctl->ysize) { vy1 = ctl->ysize; }
	for (h = h0; h <= ctl->top; h++) {
		sht = ctl->sheets[h];
		sid = sht - ctl->sheets0;
		buf = (unsigned int *) sht->buf;
		cinv = (unsigned int) sht->col_inv;
		bx0 = vx0 - sht->vx0;
		by0 = vy0 - sht->vy0;
		bx1 = vx1 - sht->vx0;
		by1 = vy1 - sht->vy0;
		if (bx0 < 0) { bx0 = 0; }
		if (by0 < 0) { by0 = 0; }
		if (bx1 > sht->bxsize) { bx1 = sht->bxsize; }
		if (by1 > sht->bysize) { by1 = sht->bysize; }
		if (sht->col_inv == -1) {
			/* 没有透明色：整块直接标记 */
			for (by = by0; by < by1; by++) {
				vy = sht->vy0 + by;
				for (bx = bx0; bx < bx1; bx++) {
					vx = sht->vx0 + bx;
					map[vy * ctl->xsize + vx] = sid;
				}
			}
		} else {
			/* 按 32 位像素比对透明色（0xFFFFFFFF） */
			for (by = by0; by < by1; by++) {
				vy = sht->vy0 + by;
				for (bx = bx0; bx < bx1; bx++) {
					vx = sht->vx0 + bx;
					if (buf[by * sht->bxsize + bx] != cinv) {
						map[vy * ctl->xsize + vx] = sid;
					}
				}
			}
		}
	}
	return;
}

void sheet_refreshsub(struct SHTCTL *ctl, int vx0, int vy0, int vx1, int vy1, int h0, int h1)
{
	int h, bx, by, vx, vy, bx0, by0, bx1, by1, sid;
	unsigned char *vram = ctl->vram, *map = ctl->map;
	unsigned int *buf, *vrow;
	struct SHEET *sht;

	/* DWM 模式：脏矩形交给 dwm.exe 合成（图层叠放/Aero 效果都在那边） */
	if (dwm_active()) {
		if (vx0 < 0) { vx0 = 0; }
		if (vy0 < 0) { vy0 = 0; }
		if (vx1 > ctl->xsize) { vx1 = ctl->xsize; }
		if (vy1 > ctl->ysize) { vy1 = ctl->ysize; }
		dwm_present(vx0, vy0, vx1, vy1);
		return;
	}
	if (vx0 < 0) { vx0 = 0; }
	if (vy0 < 0) { vy0 = 0; }
	if (vx1 > ctl->xsize) { vx1 = ctl->xsize; }
	if (vy1 > ctl->ysize) { vy1 = ctl->ysize; }
	for (h = h0; h <= h1; h++) {
		sht = ctl->sheets[h];
		buf = (unsigned int *) sht->buf;
		sid = sht - ctl->sheets0;
		bx0 = vx0 - sht->vx0;
		by0 = vy0 - sht->vy0;
		bx1 = vx1 - sht->vx0;
		by1 = vy1 - sht->vy0;
		if (bx0 < 0) { bx0 = 0; }
		if (by0 < 0) { by0 = 0; }
		if (bx1 > sht->bxsize) { bx1 = sht->bxsize; }
		if (by1 > sht->bysize) { by1 = sht->bysize; }
		for (by = by0; by < by1; by++) {
			vy = sht->vy0 + by;
			vrow = (unsigned int *) (vram + (vy * ctl->xsize) * 4);
			for (bx = bx0; bx < bx1; bx++) {
				vx = sht->vx0 + bx;
				if (map[vy * ctl->xsize + vx] == sid) {
					vrow[vx] = buf[by * sht->bxsize + bx];
				}
			}
		}
	}
	/* 帧缓冲脏矩形推送给后端（VMware SVGA 走 FIFO UPDATE+SYNC；其他后端空转） */
	svga_flush(vx0, vy0, vx1 - vx0, vy1 - vy0);
	return;
}

void sheet_updown(struct SHEET *sht, int height)
{
	struct SHTCTL *ctl = sht->ctl;
	int h, old = sht->height; /* �ݒ�O�̍������L������ */

	/* 高度钳位：不能超过当前最大层+1，也不能越过 sheet 表上界；最底层为 -1（隐藏）。
	   这是不变量：ctl->sheets[h] 在 [0, ctl->top] 之间必须有效，越界即拒绝。 */
	if (height > ctl->top + 1) {
		height = ctl->top + 1;
	}
	if (height >= MAX_SHEETS) {
		height = MAX_SHEETS - 1;
	}
	if (height < -1) {
		height = -1;
	}
	/* 已存在的层号不得被改写为越界值 */
	if (old >= 0 && old <= ctl->top && height >= MAX_SHEETS) {
		height = old;
	}
	sht->height = height; /* ������ݒ� */

	/* �ȉ��͎��sheets[]�̕��בւ� */
	if (old > height) {	/* �ȑO�����Ⴍ�Ȃ� */
		if (height >= 0) {
			/* �Ԃ̂��̂������グ�� */
			for (h = old; h > height; h--) {
				ctl->sheets[h] = ctl->sheets[h - 1];
				ctl->sheets[h]->height = h;
			}
			ctl->sheets[height] = sht;
			if (dwm_active()) {
				dwm_layer_all(ctl);
			}
			sheet_refreshmap(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, height + 1);
			sheet_refreshsub(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, height + 1, old);
		} else {	/* ��\���� */
			if (ctl->top > old) {
				/* ��ɂȂ��Ă�����̂����낷 */
				for (h = old; h < ctl->top; h++) {
					ctl->sheets[h] = ctl->sheets[h + 1];
					ctl->sheets[h]->height = h;
				}
			}
			ctl->top--; /* �\�����̉������������̂ŁA��ԏ�̍��������� */
			if (dwm_active()) {
				dwm_layer_all(ctl);
			}
			sheet_refreshmap(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, 0);
			sheet_refreshsub(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, 0, old - 1);
		}
	} else if (old < height) {	/* �ȑO���������Ȃ� */
		if (old >= 0) {
			/* �Ԃ̂��̂����������� */
			for (h = old; h < height; h++) {
				ctl->sheets[h] = ctl->sheets[h + 1];
				ctl->sheets[h]->height = h;
			}
			ctl->sheets[height] = sht;
		} else {	/* ��\����Ԃ���\����Ԃ� */
			/* ��ɂȂ���̂������グ�� */
			for (h = ctl->top; h >= height; h--) {
				ctl->sheets[h + 1] = ctl->sheets[h];
				ctl->sheets[h + 1]->height = h + 1;
			}
			ctl->sheets[height] = sht;
			ctl->top++; /* �\�����̉��������������̂ŁA��ԏ�̍����������� */
		}
		if (dwm_active()) {
			dwm_layer_all(ctl);
		}
		sheet_refreshmap(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, height);
		sheet_refreshsub(ctl, sht->vx0, sht->vy0, sht->vx0 + sht->bxsize, sht->vy0 + sht->bysize, height, height);
	}
	return;
}

void sheet_refresh(struct SHEET *sht, int bx0, int by0, int bx1, int by1)
{
	/* 窗口内坐标先钳位到 [0, bxsize] / [0, bysize]，避免负坐标或越界回绕造成花屏 */
	if (bx0 < 0) { bx0 = 0; }
	if (by0 < 0) { by0 = 0; }
	if (bx1 > sht->bxsize) { bx1 = sht->bxsize; }
	if (by1 > sht->bysize) { by1 = sht->bysize; }
	if (bx0 >= bx1 || by0 >= by1) {
		return;
	}
	if (sht->height >= 0) { /* �������\�����Ȃ�A�V�����������̏��ɉ����ĉ�ʂ�`������ */
		sheet_refreshsub(sht->ctl, sht->vx0 + bx0, sht->vy0 + by0, sht->vx0 + bx1, sht->vy0 + by1, sht->height, sht->height);
	}
	return;
}

void sheet_slide(struct SHEET *sht, int vx0, int vy0)
{
	struct SHTCTL *ctl = sht->ctl;
	int old_vx0 = sht->vx0, old_vy0 = sht->vy0;
	int w = sht->bxsize, h = sht->bysize;
	int ox0, oy0, ox1, oy1, nx0, ny0, nx1, ny1, mx0, mx1;

	sht->vx0 = vx0;
	sht->vy0 = vy0;
	if (sht->height >= 0) {
		dwm_batch_begin();	/* ���������Ķ������ϲ�Ϊһ�� Present */
		if (dwm_active()) {
			dwm_layer(sht);		/* 先更新图层坐标，再让 dwm 重合成受影响区域 */
		}
		ox0 = old_vx0; oy0 = old_vy0;
		ox1 = old_vx0 + w; oy1 = old_vy0 + h;
		nx0 = vx0; ny0 = vy0;
		nx1 = vx0 + w; ny1 = vy0 + h;
		/* map 仍整块更新：字节写代价远小于像素写，保证命中测试与后续绘制正确 */
		sheet_refreshmap(ctl, ox0, oy0, ox1, oy1, 0);
		sheet_refreshmap(ctl, nx0, ny0, nx1, ny1, sht->height);
		if (nx0 == ox0 && ny0 == oy0) {
			dwm_batch_end();
			return;
		}
		/* 只重合成"旧位置减新位置"与"新位置减旧位置"两块差集：纯平移时相交区
		   像素完全一致，不必重画。拖动一帧的像素量从"2x 窗口面积"降到
		   "两条窄带"（拖动 5px 时约 1/50）。 */
		if (nx0 > ox0) {
			sheet_refreshsub(ctl, ox0, oy0, nx0, oy1, 0, sht->height - 1);
		} else if (nx0 < ox0) {
			sheet_refreshsub(ctl, nx1, oy0, ox1, oy1, 0, sht->height - 1);
		}
		if (nx1 > ox1) {
			sheet_refreshsub(ctl, ox1, ny0, nx1, ny1, sht->height, sht->height);
		} else if (nx1 < ox1) {
			sheet_refreshsub(ctl, nx0, ny0, ox0, ny1, sht->height, sht->height);
		}
		/* 上下差集只存在于 x 重叠区间内 */
		mx0 = (nx0 > ox0) ? nx0 : ox0;
		mx1 = (nx1 < ox1) ? nx1 : ox1;
		if (mx0 < mx1) {
			if (ny0 > oy0) {
				sheet_refreshsub(ctl, mx0, oy0, mx1, ny0, 0, sht->height - 1);
			} else if (ny0 < oy0) {
				sheet_refreshsub(ctl, mx0, ny1, mx1, oy1, 0, sht->height - 1);
			}
			if (ny1 > oy1) {
				sheet_refreshsub(ctl, mx0, oy1, mx1, ny1, sht->height, sht->height);
			} else if (ny1 < oy1) {
				sheet_refreshsub(ctl, mx0, ny0, mx1, oy0, sht->height, sht->height);
			}
		}
		dwm_batch_end();
	}
	return;
}

void sheet_free(struct SHEET *sht)
{
	if (sht->height >= 0) {
		sheet_updown(sht, -1); /* �\�����Ȃ�܂���\���ɂ��� */
	}
	sht->flags = 0; /* ���g�p�}�[�N */
	return;
}
