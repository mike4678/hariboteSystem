/* dwm.c : DWM?Desktop Window Manager???? ?? ???
 *
 * ??????"?????"????????????????????
 *   1) ??????? c:\system\dwm.exe?flat exe??????????
 *   2) ???"??"????? dwm ??????????????????/??????
 *   3) ?????????? GDI ?? -> DWMCMD -> dwm.exe ????
 *   4) ????z ?/??/???/???????????????dwm ?????
 *   5) Present?dwm ????????????????????? VRAM ???????
 *
 * ??/??????????? memman ???GDI ????????? sheet.c ????
 * ??"dwm ????????"?
 */
#include "bootpack.h"
#include "cnfont.h"
#include "dwm_proto.h"
#include <string.h>

#define DWM_RING_SIZE	(256 * 1024)
#define DWM_STACK_SIZE	(64 * 1024)
#define DWM_HEAP_MIN	(8 * 1024 * 1024)
#define DWM_WAKE_DATA	0x9100

struct DWMSURF {
	int used;
	int off;
	int size;
	unsigned char *addr;
	int w, h, inv;
};

struct DWMSESS {
	int state;			/* 0=??? 1=??? 2=??? 3=??? */
	int ds_base;
	struct TASK *task;
	struct DWMHDR *hdr;
	unsigned char *heap;
	int heap_size;
	unsigned char *ring;
	int ring_size, wr, rd;
	int submit, done;
	int bump;
	int frames;
	int fn;
	int pix;		/* 累计 Present 像素数（性能探针） */
	int prs;		/* 累计 Present 次数（性能探针） */
	struct TIMER *wake;
	struct { int off, size; } fl[64];
	struct DWMSURF surf[DWM_NSURF];
	/* ???? -> sid ?????????????????? */
	unsigned char *cache_addr[16];
	int cache_sid[16];
	int fallback_n;
};

static struct DWMSESS g_dwm;
static struct DWMCMD g_tmp;
static int g_def_heap_off = 0;	/* dwm.exe 段内可用堆（由 .hrb 头算出） */
static int g_def_heap_size = 0;
static int g_dwm_ready = 0;		/* ?????? */

static void dwm_init_once(void)
{
	int i;
	if (g_dwm_ready != 0) {
		return;
	}
	g_dwm_ready = 1;
	g_dwm.state = 0;
	g_dwm.hdr = 0;
	for (i = 0; i < DWM_NSURF; i++) {
		g_dwm.surf[i].used = 0;
		g_dwm.surf[i].off = -1;
	}
	for (i = 0; i < 16; i++) {
		g_dwm.cache_addr[i] = 0;
		g_dwm.cache_sid[i] = -1;
	}
	return;
}

/* ---------- ??? ---------- */

static int dwm_align(int v)
{
	return (v + 63) & ~63;
}

static void dwm_idle(void)
{
	volatile int i;
	for (i = 0; i < 3000; i++) {
		;
	}
	return;
}

int dwm_submit_count(void)
{
	return g_dwm.submit;
}

void dwm_log(char *s)
{
	ndbg(s);
	return;
}


int dwm_state(void)
{
	dwm_init_once();
	return g_dwm.state;
}

int dwm_active(void)
{
	dwm_init_once();
	return (g_dwm.state == 2) ? 1 : 0;
}

/* ---------- ???? ---------- */

static int dwm_fl_alloc(int size)
{
	int i, off;

	for (i = 0; i < 64; i++) {
		if (g_dwm.fl[i].size >= size) {
			off = g_dwm.fl[i].off;
			g_dwm.fl[i].off += size;
			g_dwm.fl[i].size -= size;
			if (g_dwm.fl[i].size == 0) {
				g_dwm.fl[i].off = 0;
			}
			return off;
		}
	}
	if (g_dwm.bump + size > g_dwm.heap_size) {
		return -1;
	}
	off = g_dwm.bump;
	g_dwm.bump += size;
	if (g_dwm.bump > g_dwm.heap_size) {
		g_dwm.bump = g_dwm.heap_size;
	}
	return off;
}

static void dwm_fl_free(int off, int size)
{
	int i, j, t;

	if (off <= 0 || size <= 0) {
		return;
	}
	for (i = 0; i < 64; i++) {
		if (g_dwm.fl[i].size == 0) {
			g_dwm.fl[i].off = off;
			g_dwm.fl[i].size = size;
			break;
		}
	}
	/* ??????????? */
	for (i = 0; i < 63; i++) {
		for (j = i + 1; j < 64; j++) {
			if (g_dwm.fl[j].size != 0 &&
					(g_dwm.fl[i].size == 0 || g_dwm.fl[j].off < g_dwm.fl[i].off)) {
				t = g_dwm.fl[i].off; g_dwm.fl[i].off = g_dwm.fl[j].off; g_dwm.fl[j].off = t;
				t = g_dwm.fl[i].size; g_dwm.fl[i].size = g_dwm.fl[j].size; g_dwm.fl[j].size = t;
			}
		}
	}
	for (i = 0; i < 63; i++) {
		if (g_dwm.fl[i].size != 0 && g_dwm.fl[i + 1].size != 0 &&
				g_dwm.fl[i].off + g_dwm.fl[i].size == g_dwm.fl[i + 1].off) {
			g_dwm.fl[i].size += g_dwm.fl[i + 1].size;
			g_dwm.fl[i + 1].off = 0;
			g_dwm.fl[i + 1].size = 0;
			i--;
		}
	}
	return;
}

/* ---------- ?????????? ---------- */

static int dwm_find_sid(unsigned char *buf)
{
	int i, h;
	unsigned int a;

	if (buf == 0) {
		return -1;
	}
	a = (unsigned int) buf;
	h = (int) ((a >> 6) & 15);
	if (g_dwm.cache_addr[h] == buf) {
		return g_dwm.cache_sid[h];
	}
	for (i = 0; i < DWM_NSURF; i++) {
		if (g_dwm.surf[i].used != 0 && g_dwm.surf[i].addr == buf) {
			g_dwm.cache_addr[h] = buf;
			g_dwm.cache_sid[h] = i;
			return i;
		}
	}
	g_dwm.cache_addr[h] = 0;
	g_dwm.cache_sid[h] = -1;
	return -1;
}

int dwm_sid_of(unsigned char *buf)
{
	if (g_dwm.state != 2) {
		return -1;
	}
	return dwm_find_sid(buf);
}

/* ?????????dwm ????????? memman????????? */
unsigned char *dwm_buf_alloc(int w, int h, int col_inv)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct DWMSURF *s;
	int i, size, off;

	dwm_init_once();
	if (g_dwm.state != 2 || w <= 0 || h <= 0) {
		return (unsigned char *) memman_alloc_4k(memman, w * h * 4);
	}
	for (i = 0; i < DWM_NSURF; i++) {
		if (g_dwm.surf[i].used == 0) {
			break;
		}
	}
	if (i >= DWM_NSURF) {
		dwm_fallback("surface table full");
		goto legacy;
	}
	size = dwm_align(w * h * 4);
	off = dwm_fl_alloc(size);
	if (off < 0) {
		dwm_fallback("heap exhausted");
		goto legacy;
	}
	s = &g_dwm.surf[i];
	s->used = 1;
	s->off = off;
	s->size = size;
	s->addr = g_dwm.heap + off;
	s->w = w;
	s->h = h;
	s->inv = col_inv;
	g_dwm.hdr->s_off[i] = off;
	g_dwm.hdr->s_w[i] = w;
	g_dwm.hdr->s_h[i] = h;
	g_dwm.hdr->s_inv[i] = col_inv;
	g_dwm.hdr->l_z[i] = -1;
	g_dwm.hdr->l_anim[i] = 0;
	g_dwm.hdr->l_win[i] = 0;
	/* ???????????????????????????
	 * ??????????dwm ???????????????
	 * ????????????????????????????????????? */
	{
		unsigned int *px = (unsigned int *) s->addr;
		unsigned int col = (col_inv >= 0) ? (unsigned int) col_inv : 0xFF000000;
		int k;
		for (k = 0; k < w * h; k++) {
			px[k] = col;
		}
	}
	g_dwm.cache_addr[(int) (((unsigned int) s->addr >> 6) & 15)] = s->addr;
	g_dwm.cache_sid[(int) (((unsigned int) s->addr >> 6) & 15)] = i;
	return s->addr;

legacy:
	return (unsigned char *) memman_alloc_4k(memman, w * h * 4);
}

void dwm_buf_free(unsigned char *buf, int size)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	int sid;

	dwm_init_once();
	sid = dwm_find_sid(buf);
	if (sid >= 0) {
		dwm_fl_free(g_dwm.surf[sid].off, g_dwm.surf[sid].size);
		g_dwm.surf[sid].used = 0;
		g_dwm.surf[sid].off = -1;
		g_dwm.surf[sid].addr = 0;
		g_dwm.hdr->s_off[sid] = -1;
		g_dwm.hdr->l_z[sid] = -1;
		g_dwm.hdr->l_anim[sid] = 0;
		g_dwm.cache_addr[0] = 0;
		return;
	}
	memman_free_4k(memman, (int) buf, size);
	return;
}

/* ???????????????dwm ????? */
void dwm_layer(struct SHEET *sht)
{
	int sid;

	if (g_dwm.state != 2 || sht == 0) {
		return;
	}
	sid = dwm_find_sid(sht->buf);
	if (sid < 0) {
		return;
	}
	if (sht->height < 0) {
		g_dwm.hdr->l_z[sid] = -1;
		g_dwm.hdr->l_anim[sid] = 0;
		return;
	}
	if (g_dwm.hdr->l_z[sid] < 0 && g_dwm.hdr->l_anim[sid] == 0) {
		g_dwm.hdr->l_anim[sid] = g_dwm.hdr->tick;	/* ????????? */
	}
	g_dwm.hdr->l_z[sid] = sht->height;
	g_dwm.hdr->l_x[sid] = sht->vx0;
	g_dwm.hdr->l_y[sid] = sht->vy0;
	g_dwm.hdr->l_win[sid] = ((sht->title[0] != 0) && ((sht->flags & SHTF_NOCHROME) == 0)) ? 1 : 0;
	return;
}

void dwm_sheet_bind(struct SHEET *sht)
{
	int sid;

	if (sht == 0) {
		return;
	}
	if (g_dwm.state != 2) {
		sht->sid = -1;
		return;
	}
	sid = dwm_find_sid(sht->buf);
	sht->sid = sid;
	if (sid >= 0) {
		dwm_layer(sht);
	}
	return;
}

/* ?????????????????????????? */
void dwm_layer_all(struct SHTCTL *ctl)
{
	int i;
	struct SHEET *sht;

	if (g_dwm.state != 2 || ctl == 0) {
		return;
	}
	for (i = 0; i < MAX_SHEETS; i++) {
		sht = &ctl->sheets0[i];
		if ((sht->flags & 1) == 0) {
			continue;
		}
		dwm_layer(sht);
	}
	/* 图层结构变化（新建/隐藏/换序）后整屏重合成一次：
	 * 只按脏矩形补画会留下旧内容残影，整屏一次最稳 */
	dwm_present(0, 0, ctl->xsize, ctl->ysize);
	return;
}

/* 下发窗口标题：标题栏由 dwm.exe 统一绘制，内核只送文本与激活状态 */
void dwm_set_title(unsigned char *buf, char *title, int act)
{
	int sid, n;
	struct DWMCMD *c;

	sid = dwm_sid_of(buf);
	if (sid < 0) {
		return;
	}
	c = dwm_newcmd(DWMC_TITLE, sid);
	if (c == 0) {
		return;
	}
	n = 0;
	while (title[n] != 0 && n < DWM_TEXTMAX) {
		c->text[n] = title[n];
		n++;
	}
	c->x1 = n;
	c->n = act;
	dwm_commit(c);
	return;
}

void dwm_tick(void){
	if (g_dwm.state == 2 && g_dwm.hdr != 0) {
		g_dwm.hdr->tick = timerctl.count;
	}
	return;
}

/* ---------- ??? ---------- */

static int dwm_pending(void)
{
	int d;

	d = g_dwm.wr - g_dwm.rd;
	if (d < 0) {
		d += g_dwm.ring_size;
	}
	return d;
}

static void dwm_ring_put(unsigned char *p, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		g_dwm.ring[g_dwm.wr] = p[i];
		g_dwm.wr++;
		if (g_dwm.wr >= g_dwm.ring_size) {
			g_dwm.wr = 0;
		}
	}
	return;
}

struct DWMCMD *dwm_newcmd(int op, int sid)
{
	if (g_dwm.state != 2) {
		return 0;
	}
	memset(&g_tmp, 0, sizeof(g_tmp));
	g_tmp.op = op;
	g_tmp.sid = sid;
	g_tmp.cx1 = 0x7fffffff;
	g_tmp.cy1 = 0x7fffffff;
	return &g_tmp;
}

int dwm_commit(struct DWMCMD *c)
{
	if (g_dwm.state != 2 || c == 0) {
		return 0;
	}
	if (dwm_pending() + (int) sizeof(struct DWMCMD) > g_dwm.ring_size - 256) {
		dwm_sync();
		if (g_dwm.state != 2) {
			return 0;
		}
		while (dwm_pending() + (int) sizeof(struct DWMCMD) > g_dwm.ring_size - 256) {
			io_sti();
			dwm_idle();
			if (g_dwm.state != 2) {
				return 0;
			}
		}
	}
	io_cli();
	dwm_ring_put((unsigned char *) c, sizeof(struct DWMCMD));
	g_dwm.submit++;
	io_sti();
	/* 不再每条命令都做一次任务切换（那是最主要的卡顿来源）：
	 * 只在环形缓冲区快满时唤醒 dwm 排空，其余交给 dwm_sync() 统一推进 */
	if (g_dwm.task != 0 && dwm_pending() > g_dwm.ring_size / 2) {
		task_run(g_dwm.task, -1, 0);
	}
	return 1;
}

/* ?? dwm ???????????????????????? */
void dwm_sync(void)
{
	int t0;

	if (g_dwm.state != 2) {
		return;
	}
	dwm_flush();		/* 一帧只发一次 Present */
	if (g_dwm.done >= g_dwm.submit && dwm_pending() == 0) {
		return;
	}
	if (g_dwm.task != 0) {
		task_run(g_dwm.task, -1, 0);
	}
	t0 = timerctl.count;
	while (g_dwm.state == 2 && (g_dwm.done < g_dwm.submit || dwm_pending() != 0)) {
		io_sti();
		dwm_idle();
		if (timerctl.count - t0 > 600) {
			ndbg("DWM sync timeout: submit=");
			dbg_dec(g_dwm.submit);
			ndbg(" done=");
			dbg_dec(g_dwm.done);
			ndbg(" pending=");
			dbg_dec(dwm_pending());
			ndbg(" flags=");
			dbg_dec(g_dwm.task->flags);
			ndbg(" fifo=");
			dbg_dec(fifo32_status(&g_dwm.task->fifo));
			ndbg("\r\n");
			dwm_fallback("sync timeout");
			return;
		}
	}
	return;
}

/* 合成脏矩形队列：一帧内可累积多个小矩形（拖动窗口时"旧位置+新位置"各一个），
 * 合并只在重叠时发生，避免把两个分离的小矩形并成一个大矩形拖慢合成 */
#define DWM_MAXRECT	64
static int g_pn = 0;
static int g_pr[DWM_MAXRECT][4];
static int g_batch = 0;		/* >0 时挂起 Present（批量重绘期间不闪屏） */

int dwm_busy(void)
{
	if (g_dwm.state != 2) {
		return 0;
	}
	if (g_pn > 0) {
		return 1;
	}
	if (g_dwm.done < g_dwm.submit) {
		return 1;
	}
	return (dwm_pending() != 0) ? 1 : 0;
}

void dwm_batch_begin(void)
{
	g_batch++;
	return;
}

void dwm_batch_end(void)
{
	if (g_batch > 0) {
		g_batch--;
	}
	return;
}

void dwm_present(int x0, int y0, int x1, int y1)
{
	int i, t;

	if (g_dwm.state != 2) {
		return;
	}
	if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
	if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
	if (x0 < 0) { x0 = 0; }
	if (y0 < 0) { y0 = 0; }
	if (x1 > 4096) { x1 = 4096; }
	if (y1 > 4096) { y1 = 4096; }
	for (i = 0; i < g_pn; i++) {
		if (!(x1 < g_pr[i][0] || x0 > g_pr[i][2] || y1 < g_pr[i][1] || y0 > g_pr[i][3])) {
			/* 与已有矩形相交 → 合并 */
			if (x0 < g_pr[i][0]) { g_pr[i][0] = x0; }
			if (y0 < g_pr[i][1]) { g_pr[i][1] = y0; }
			if (x1 > g_pr[i][2]) { g_pr[i][2] = x1; }
			if (y1 > g_pr[i][3]) { g_pr[i][3] = y1; }
			return;
		}
	}
	if (g_pn < DWM_MAXRECT) {
		g_pr[g_pn][0] = x0;
		g_pr[g_pn][1] = y0;
		g_pr[g_pn][2] = x1;
		g_pr[g_pn][3] = y1;
		g_pn++;
		return;
	}
	/* 队列满：并到第一块里 */
	if (x0 < g_pr[0][0]) { g_pr[0][0] = x0; }
	if (y0 < g_pr[0][1]) { g_pr[0][1] = y0; }
	if (x1 > g_pr[0][2]) { g_pr[0][2] = x1; }
	if (y1 > g_pr[0][3]) { g_pr[0][3] = y1; }
	return;
}

/* 把累积的脏矩形真正下发给 dwm.exe（一帧一次，可多块） */
void dwm_flush(void)
{
	struct DWMCMD *c;
	int i, n;
	int r[DWM_MAXRECT][4];

	if (g_pn == 0) {
		return;
	}
	if (g_batch > 0) {
		return;		/* 批量重绘中：只累积，不刷屏 */
	}
	n = g_pn;
	for (i = 0; i < n; i++) {
		r[i][0] = g_pr[i][0]; r[i][1] = g_pr[i][1];
		r[i][2] = g_pr[i][2]; r[i][3] = g_pr[i][3];
	}
	g_pn = 0;		/* 先清空，避免 commit 内递归 flush 重复下发 */
	if (g_dwm.state != 2) {
		return;
	}
	for (i = 0; i < n; i++) {
		c = dwm_newcmd(DWMC_PRESENT, 0);
		if (c == 0) {
			return;
		}
		c->x0 = r[i][0]; c->y0 = r[i][1]; c->x1 = r[i][2]; c->y1 = r[i][3];
		dwm_commit(c);
	}
	return;
}

/* ---------- ????????????? dwm ???? ---------- */

int dwm_setmode(int w, int h)
{
	struct DWMCMD *c;
	int old_off, old_size, noff;

	if (g_dwm.state != 2 || w <= 0 || h <= 0) {
		return -1;
	}
	dwm_sync();
	if (g_dwm.state != 2) {
		return -1;
	}
	noff = dwm_fl_alloc(dwm_align(w * h * 4));
	if (noff < 0) {
		dwm_fallback("front buffer for new mode");
		return -1;
	}
	old_off = g_dwm.hdr->front_off;
	old_size = dwm_align(g_dwm.hdr->scr_w * g_dwm.hdr->scr_h * 4);
	g_dwm.hdr->scr_w = w;
	g_dwm.hdr->scr_h = h;
	g_dwm.hdr->front_off = noff;
	c = dwm_newcmd(DWMC_SETMODE, 0);
	if (c != 0) {
		dwm_commit(c);
	}
	dwm_fl_free(old_off, old_size);
	dwm_present(0, 0, w, h);
	dwm_sync();
	return 0;
}

/* ---------- ???dwm ????????? memman????????? ---------- */

void dwm_fallback(char *why)
{
	struct SHTCTL *ctl = (struct SHTCTL *) *((int *) 0x0fe4);
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct SHEET *sht;
	unsigned char *nb;
	int i, j, n = 0;

	if (g_dwm.state != 2 && g_dwm.state != 1) {
		return;
	}
	dwm_log("DWM fallback: ");
	dwm_log(why);
	dwm_log("\r\n");
	g_dwm.fallback_n++;
	if (g_dwm.state == 2 && ctl != 0) {
		for (i = 0; i < DWM_NSURF; i++) {
			if (g_dwm.surf[i].used == 0) {
				continue;
			}
			nb = (unsigned char *) memman_alloc_4k(memman,
					g_dwm.surf[i].w * g_dwm.surf[i].h * 4);
			if (nb == 0) {
				continue;
			}
			/* dwm ??????????????? */
			memcpy(nb, g_dwm.surf[i].addr, g_dwm.surf[i].w * g_dwm.surf[i].h * 4);
			for (j = 0; j < MAX_SHEETS; j++) {
				sht = &ctl->sheets0[j];
				if ((sht->flags & 1) != 0 && sht->buf == g_dwm.surf[i].addr) {
					sht->buf = nb;
					sht->sid = -1;
				}
			}
			g_dwm.surf[i].used = 0;
		}
		for (i = 0; i < 16; i++) {
			g_dwm.cache_addr[i] = 0;
			g_dwm.cache_sid[i] = -1;
		}
	}
	g_dwm.state = 0;
	if (g_dwm.hdr != 0) {
		g_dwm.hdr->active = 0;
	}
	if (g_dwm.task != 0) {
		task_sleep(g_dwm.task);
	}
	/* ???????? + ??? */
	if (g_desk_built != 0 && sht_back_g != 0) {
		desktop_refresh_all();
	}
	return;
}

void dwm_poll(void)
{
	static int dpn = 0;
	if (g_dwm.state == 2) {
		g_dwm.hdr->tick = timerctl.count;
	}
	return;
}

/* ---------- dwm.exe ????? ---------- */

int dwm_api_attach(int heap_off, int heap_size)
{
	struct TASK *task = task_now();
	struct DWMHDR *hdr;
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *heap;
	int i, front;

	dwm_init_once();
	if (g_dwm.state != 1) {
		return -1;
	}
	if (task != g_dwm.task) {
		return -2;
	}
	if (heap_off == 0 && heap_size == 0) {
		/* 应用自己读不到 .hrb 头（数据段 offset 0 不是文件头），
		 * 由内核按栈/数据/预留区的大小算出可用堆，再回传给应用 */
		heap_off = g_def_heap_off;
		heap_size = g_def_heap_size;
	}
	if (heap_size < DWM_HEAP_MIN || heap_off < 0) {
		return -3;
	}
	heap = (unsigned char *) (task->ds_base + heap_off);
	g_dwm.ds_base = task->ds_base;
	g_dwm.heap = heap;
	g_dwm.heap_size = heap_size;
	g_dwm.hdr = (struct DWMHDR *) (heap + DWM_HDR_OFF);
	memset(g_dwm.hdr, 0, sizeof(struct DWMHDR));
	hdr = g_dwm.hdr;
	hdr->magic = DWM_MAGIC;
	hdr->version = DWM_VERSION;
	hdr->heap_off = heap_off;
	hdr->heap_size = heap_size;
	hdr->scr_w = binfo->scrnx;
	hdr->scr_h = binfo->scrny;
	hdr->tick = timerctl.count;
	hdr->effect = DWMF_SHADOW | DWMF_ROUND | DWMF_FADE;
	for (i = 0; i < DWM_NSURF; i++) {
		hdr->s_off[i] = -1;
		hdr->s_w[i] = 0;
		hdr->s_h[i] = 0;
		hdr->s_inv[i] = -1;
		hdr->l_z[i] = -1;
		hdr->l_x[i] = 0;
		hdr->l_y[i] = 0;
		hdr->l_win[i] = 0;
		hdr->l_anim[i] = 0;
	}
	/* ASCII 8x16 + 全量 GB18030 字模灌入 dwm 堆（#71） */
	{
		extern char hankaku[4096];
		unsigned char *ff = cn_full_data();
		int fn = cn_full_count();
		memcpy(heap + DWM_HANKAKU_OFF, hankaku, DWM_HANKAKU_SIZE);
		hdr->pad0 = fn;					/* 全量字形数 */
		hdr->pad1 = 0;
		hdr->pad2 = 0;
		if (ff != 0 && fn > 0) {
			memcpy(heap + DWM_FONTIDX_OFF, ff + 16, fn * 4);
			memcpy(heap + DWM_FONTGLY_OFF, ff + 16 + fn * 4, fn * 32);
			hdr->pad2 = 1;
		}
	}
	/* ???????????? */
	front = DWM_ARENA_OFF;
	hdr->front_off = front;
	g_dwm.bump = front + dwm_align(binfo->scrnx * binfo->scrny * 4);
	g_dwm.fl[0].off = 0;
	g_dwm.fl[0].size = 0;
	for (i = 1; i < 64; i++) {
		g_dwm.fl[i].off = 0;
		g_dwm.fl[i].size = 0;
	}
	g_dwm.state = 2;
	hdr->active = 1;
	g_dwm.wr = 0;
	g_dwm.rd = 0;
	g_dwm.submit = 0;
	g_dwm.done = 0;
	g_dwm.frames = 0;
	if (g_dwm.wake == 0) {
		g_dwm.wake = timer_alloc();
		if (g_dwm.wake != 0) {
			timer_init(g_dwm.wake, &task->fifo, DWM_WAKE_DATA);
		}
	}
	ndbg("DWM attach ok\r\n");
	return heap_off;		/* 回传给应用当堆基址（段内偏移） */
}

int dwm_api_wait(int ms)
{
	struct TASK *task = task_now();
	int v;

	if (g_dwm.state != 2) {
		/* ???/???? dwm ??????? */
		task_sleep(task);
		return 0;
	}
	if (dwm_pending() >= (int) sizeof(struct DWMCMD)) {
		return dwm_pending();
	}
	if (ms <= 0) {
		task_sleep(task);
		return dwm_pending();
	}
	timer_settime(g_dwm.wake, (unsigned int) (ms / 10 + 1));
	io_sti();
	task_sleep(task);
	timer_cancel(g_dwm.wake);
	while (fifo32_status(&task->fifo) > 0) {
		v = fifo32_get(&task->fifo);
		if (v == DWM_WAKE_DATA) {
			break;
		}
	}
	return dwm_pending();
}

int dwm_api_getcmd(int dst, int max)
{
	struct TASK *task = task_now();
	unsigned char *d = (unsigned char *) (task->ds_base + dst);
	int n = 0, k;
	unsigned char *p;

	if (g_dwm.state != 2) {
		return 0;
	}
	while (max - n >= (int) sizeof(struct DWMCMD) &&
			dwm_pending() >= (int) sizeof(struct DWMCMD)) {
		p = (unsigned char *) &g_tmp;
		for (k = 0; k < (int) sizeof(struct DWMCMD); k++) {
			p[k] = g_dwm.ring[g_dwm.rd];
			g_dwm.rd++;
			if (g_dwm.rd >= g_dwm.ring_size) {
				g_dwm.rd = 0;
			}
		}
		memcpy(d + n, p, sizeof(struct DWMCMD));
		n += sizeof(struct DWMCMD);
	}
	/* submit 按“命令条数”计，出队即视为已消费，done 同步累加同样条数，
	 * 否则/批次对不上会让 dwm_sync 永远等不到 */
	g_dwm.done += n / (int) sizeof(struct DWMCMD);
	return n;
}

int dwm_api_present(int src_off, int x, int y, int w, int h)
{
	struct TASK *task = task_now();
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	unsigned char *src, *dst;
	int base, pitch, row, cx, cy;

	if (g_dwm.state != 2) {
		return -1;
	}
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > binfo->scrnx) { w = binfo->scrnx - x; }
	if (y + h > binfo->scrny) { h = binfo->scrny - y; }
	if (w <= 0 || h <= 0) {
		return 0;
	}
	src = (unsigned char *) (task->ds_base + src_off);
	pitch = binfo->scrnx * 4;
	base = (task->ds_base + src_off) - (int) (g_dwm.heap + g_dwm.hdr->front_off);
	(void) base;
	for (row = 0; row < h; row++) {
		cy = y + row;
		dst = (unsigned char *) binfo->vram + (cy * pitch) + x * 4;
		cx = (cy * binfo->scrnx + x) * 4;
		memcpy(dst, src + cx, w * 4);
	}
	svga_flush(x, y, w, h);
	g_dwm.frames++;
	g_dwm.pix += w * h;
	g_dwm.prs++;
	g_dwm.hdr->frames = g_dwm.frames;
	return 0;
}

int dwm_pix_count(void)
{
	return g_dwm.pix;
}

int dwm_present_count(void)
{
	return g_dwm.prs;
}

int dwm_api_done(void)
{
	if (g_dwm.state != 2) {
		return -1;
	}
	g_dwm.done++;
	return g_dwm.done;
}

/* 调试：打印当前图层表 */
extern int mouse_pk_g;
extern int mouse_raw_g;

void dwm_dump_layers(void)
{
	int i;

	if (g_dwm.state != 2) {
		ndbg("DWM dump: inactive\r\n");
		return;
	}
	ndbg("heap=");
	dbg_dec((int) g_dwm.heap);
	ndbg("\r\n");
	ndbg("mpk=");
	dbg_dec(mouse_pk_g);
	ndbg("/");
	dbg_dec(mouse_raw_g);
	ndbg("\r\n");
	for (i = 0; i < DWM_NSURF; i++) {
		if (g_dwm.hdr->s_off[i] < 0) {
			continue;
		}
		ndbg("L");
		dbg_dec(i);
		ndbg(" off=");
		dbg_dec(g_dwm.hdr->s_off[i]);
		ndbg(" z=");
		dbg_dec(g_dwm.hdr->l_z[i]);
		ndbg(" x=");
		dbg_dec(g_dwm.hdr->l_x[i]);
		ndbg(" y=");
		dbg_dec(g_dwm.hdr->l_y[i]);
		ndbg(" w=");
		dbg_dec(g_dwm.hdr->s_w[i]);
		ndbg(" h=");
		dbg_dec(g_dwm.hdr->s_h[i]);
		ndbg(" win=");
		dbg_dec(g_dwm.hdr->l_win[i]);
		ndbg(" inv=");
		dbg_dec(g_dwm.hdr->s_inv[i]);
		ndbg("\r\n");
	}
	return;
}

/* ---------- ?? dwm.exe ---------- */

void dwm_task_main(void)
{
	task_fpu_restore_now();	/* first entry: clears TS, loads own x87 state */
	struct TASK *task = task_now();
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct FAT32ENT ent;
	struct FAT32ENT *ep;
	unsigned char *p = 0, *q = 0;
	unsigned int cl;
	int appsiz = 0, segsiz = 0, esp, datsiz, dathrb, i;

	ndbg("DWM: task entered\r\n");

	cl = f32_resolve("SYSTEM", 0);
	ep = 0;
	if (cl != 0) {
		if (f32_find_at(cl, "DWM.EXE", &ent) != 0) {
			ep = &ent;
		}
	}
	if (ep == 0) {
		ep = f32_find("DWM.EXE");
	}
	if (ep == 0) {
		dwm_log("DWM: dwm.exe not found\r\n");
		goto out;
	}
	appsiz = ep->size;
	p = f32_read(ep, &appsiz);
	ndbg("DWM: exe found, size=");
	dbg_dec(appsiz);
	ndbg("\r\n");
	if (p == 0 || appsiz < 40 || *p != 0x00 || strncmp((char *) p + 4, "Hari", 4) != 0) {
		dwm_log("DWM: bad exe format\r\n");
		goto out;
	}
	segsiz = *((int *) (p + 0x0000));
	esp    = *((int *) (p + 0x000c));
	datsiz = *((int *) (p + 0x0010));
	dathrb = *((int *) (p + 0x0014));
	if (segsiz < 1024 * 1024) {
		dwm_log("DWM: bad segment\r\n");
		goto out;
	}
	q = (unsigned char *) memman_alloc_4k(memman, segsiz);
	if (q == 0) {
		dwm_log("DWM: no memory for heap\r\n");
		goto out;
	}
	/* 栈与数据之后就是 .hrb 预留的 malloc 区，交给 dwm.exe 当表面堆 */
	g_def_heap_off = (esp + datsiz + 0xfff) & ~0xfff;
	g_def_heap_size = (segsiz - g_def_heap_off) & ~0xfff;
	ndbg("DWM: segsiz=");
	dbg_dec(segsiz);
	ndbg(" heap_off=");
	dbg_dec(g_def_heap_off);
	ndbg(" heap_size=");
	dbg_dec(g_def_heap_size);
	ndbg("\r\n");
	task->ds_base = (int) q;
	set_segmdesc(task->ldt + 0, appsiz - 1, (int) p, AR_CODE32_ER + 0x60);
	set_segmdesc(task->ldt + 1, segsiz - 1, (int) q, AR_DATA32_RW + 0x60);
	for (i = 0; i < datsiz; i++) {
		q[esp + i] = p[dathrb + i];
	}
	/* ?????????????/API 1-3 ?? */
	ndbg("DWM: enter ring3\r\n");
	start_app(0x1b, 0 * 8 + 4, esp, 1 * 8 + 4, &(task->tss.esp0));
	/* ?????? dwm ????? */
	dwm_log("DWM: dwm.exe exited\r\n");

out:
	g_dwm.state = 3;
	task->flags = 0;
	task_fpu_release(task);
	if (q != 0) {
		memman_free_4k(memman, (int) q, segsiz);
	}
	if (p != 0) {
		memman_free_4k(memman, (int) p, appsiz);
	}
	if (g_desk_built == 0) {
		/* ?????????????????? */
		g_dwm.state = 0;
	}
	for (;;) {
		task_sleep(task);
	}
	return;
}

struct TASK *dwm_start(void)
{
	struct MEMMAN *memman = (struct MEMMAN *) MEMMAN_ADDR;
	struct TASK *task;
	struct CONSOLE *cons;
	int *fifobuf;
	int t0, i;

	dwm_init_once();
	if (g_dwm.state != 0) {
		return g_dwm.task;
	}
	g_dwm.ring = (unsigned char *) memman_alloc_4k(memman, DWM_RING_SIZE);
	if (g_dwm.ring == 0) {
		return 0;
	}
	g_dwm.ring_size = DWM_RING_SIZE;
	g_dwm.wr = 0;
	g_dwm.rd = 0;
	g_dwm.submit = 0;
	g_dwm.done = 0;

	task = task_alloc();
	if (task == 0) {
		return 0;
	}
	task->cons_stack = memman_alloc_4k(memman, DWM_STACK_SIZE);
	fifobuf = (int *) memman_alloc_4k(memman, 32 * 4);
	cons = (struct CONSOLE *) memman_alloc_4k(memman, sizeof(struct CONSOLE));
	if (task->cons_stack == 0 || fifobuf == 0 || cons == 0) {
		return 0;
	}
	task->cons = cons;
	cons->sht = 0;
	cons->cur_x = 8;
	cons->cur_y = 8;
	cons->cur_c = -1;
	cons->timer = 0;
	task->tss.esp = task->cons_stack + DWM_STACK_SIZE - 16;
	task->tss.eip = (int) &dwm_task_main;
	task->tss.es = 1 * 8;
	task->tss.cs = 2 * 8;
	task->tss.ss = 1 * 8;
	task->tss.ds = 1 * 8;
	task->tss.fs = 1 * 8;
	task->tss.gs = 1 * 8;
	fifo32_init(&task->fifo, 32, fifobuf, task);
	setname(task->name, "dwm");
	task->parent = task_now();
	task->parent_pid = task->parent ? (int)(task->parent - taskctl->tasks0) : -1;
	task_set_cmdline(task, "dwm.exe");
	g_dwm.task = task;
	g_dwm.state = 1;
	/* level 0?dwm ?????????????level 1??
	 * ?? syncy ????????? ?? ???????????"?"? */
	task_run(task, 1, 1);
	ndbg("DWM: task_run sel=");
	dbg_hex(task->sel);
	ndbg(" cs=");
	dbg_hex(task->tss.cs);
	ndbg(" esp=");
	dbg_hex(task->tss.esp);
	ndbg(" eip=");
	dbg_hex(task->tss.eip);
	ndbg(" ss=");
	dbg_hex(task->tss.ss);
	ndbg(" ldtr=");
	dbg_hex(task->tss.ldtr);
	ndbg("\r\n");
	{
		struct SEGMENT_DESCRIPTOR *gdt = (struct SEGMENT_DESCRIPTOR *) ADR_GDT;
		struct SEGMENT_DESCRIPTOR *d = gdt + (task->sel / 8);
		unsigned char *b = (unsigned char *) d;
		ndbg("DWM: gdt=");
		for (i = 0; i < 8; i++) {
			dbg_hex(b[i]);
			ndbg(" ");
		}
		ndbg("\r\n");
	}
	dwm_log("DWM: launching SYSTEM\\DWM.EXE\r\n");

	/* ? attach??? 6 ???dwm ?? level 0??????????????????
	 * ???????????????????????? */
	t0 = timerctl.count;
	while (g_dwm.state == 1) {
		io_sti();
		dwm_idle();
		if (timerctl.count - t0 > 600) {
			dwm_log("DWM: attach timeout\r\n");
			break;
		}
	}
	if (g_dwm.state != 2) {
		dwm_log("DWM: inactive, using legacy renderer\r\n");
		return task;
	}
	return task;
}





