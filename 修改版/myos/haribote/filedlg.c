/*
 * filedlg.c - File open / save dialog (ledger #67, matrix H.4).
 *
 * Reusable internal-app dialog: enumerates the current directory, lets the
 * user pick a folder/file, and either reads the chosen file into the shared
 * document buffer (open) or writes the shared document to the chosen name
 * (save). The dialog runs as its own task; the host app passes its document
 * buffer pointer, capacity and length pointer before opening.
 *
 * Task-fifo pattern follows logview.c / note.c.
 */

#include "bootpack.h"
#include "string.h"

#define FD_W      440
#define FD_H      320
#define FD_MAXF   64
#define FD_ROWS   14
#define FD_ROWH   18
#define FD_NAME   64

/* GBK labels */
#define T_OPEN    "\xB4\xF2\xBF\xAA\xCE\xC4\xBC\xFE"	/* 打开文件 */
#define T_SAVE    "\xB1\xA3\xB4\xE6\xCE\xAA\xCE\xF3"	/* 保存为   */
#define BTN_OK    "\xC8\xB7\xB6\xA8"			/* 确定     */
#define BTN_CANC  "\xC8\xA5\xCF\xFB"			/* 取消     */
#define LAB_DIR   "[D]"
#define LAB_NAME  "\xCE\xC4\xBC\xFE\xC3\xFB"		/* 文件名   */

static struct FAT32ENT fd_list[FD_MAXF];
static int fd_n = 0;
static unsigned int fd_dir;
static int fd_sel = 0;
static char fd_name[FD_NAME];
static int fd_mode;				/* 0 = open, 1 = save */
static char *fd_doc;
static int fd_doc_max;
static int *fd_doc_len;
static int fd_result;	/* -1 对话框进行中 / 0 取消或失败 / 1 写回或读取成功 */

static void fd_enum(void)
{
	fd_n = f32_list_at(fd_dir, fd_list, FD_MAXF);
	if (fd_sel >= fd_n) {
		fd_sel = 0;
	}
	return;
}

static int fd_isdir(int i)
{
	return (i >= 0 && i < fd_n && (fd_list[i].attr & 0x10) != 0);
}

static void fd_enter_dir(int i)
{
	if (!fd_isdir(i)) {
		return;
	}
	if (fd_list[i].cluster >= 2) {
		f32_chdir(fd_list[i].cluster);
		fd_dir = fd_list[i].cluster;
		fd_enum();
	}
	return;
}

static void fd_pick_file(int i)
{
	int k;
	if (i < 0 || i >= fd_n || fd_isdir(i)) {
		return;
	}
	for (k = 0; k < FD_NAME - 1 && fd_list[i].name[k] != 0; k++) {
		fd_name[k] = fd_list[i].name[k];
	}
	fd_name[k] = 0;
	return;
}

static int fd_do_open(void)
{
	unsigned char *p;
	int size, i, c;
	if (fd_name[0] == 0 || fd_doc == 0) {
		return 0;
	}
	p = f32_read_at(fd_dir, fd_name, &size);
	if (p == 0) {
		return 0;
	}
	fd_doc_len[0] = 0;
	for (i = 0; i < size && fd_doc_len[0] < fd_doc_max - 1; i++) {
		c = p[i];
		if (c == '\r') {
			continue;
		}
		fd_doc[fd_doc_len[0]++] = (char) c;
	}
	fd_doc[fd_doc_len[0]] = 0;
	memman_free_4k((struct MEMMAN *) MEMMAN_ADDR, (unsigned int) p,
			(unsigned int) ((size + 4095) & ~4095));
	return 1;
}

static int fd_do_save(void)
{
	int rc;
	if (fd_name[0] == 0 || fd_doc == 0) {
		return 0;
	}
	f32_delete_at(fd_dir, fd_name);
	rc = f32_create_at(fd_dir, fd_name, fd_doc, (unsigned int) fd_doc_len[0]);
	return (rc == 0) ? 1 : 0;
}

/* 宿主应用轮询：-1 进行中 / 0 取消或失败 / 1 成功 */
int fd_get_result(void)
{
	return fd_result;
}

static void fd_draw(struct SHEET *sht)
{
	unsigned char *buf = sht->buf;
	int W = sht->bxsize, H = sht->bysize;
	int i, y, k;
	char row[FD_NAME + 6];

	/* list panel */
	boxfill8(buf, W, COL8_ffffff, 8, 36, W - 9, 36 + FD_ROWS * FD_ROWH - 1);

	for (i = 0; i < fd_n && i < FD_ROWS; i++) {
		y = 36 + i * FD_ROWH;
		if (i == fd_sel) {
			boxfill8(buf, W, COL8_000080, 8, y, W - 10, y + FD_ROWH - 1);
		}
		if (fd_isdir(i)) {
			k = 0;
			row[k++] = LAB_DIR[0];
			row[k++] = LAB_DIR[1];
			row[k++] = LAB_DIR[2];
			row[k++] = ' ';
			strncpy(row + k, fd_list[i].name, FD_NAME - 5);
			row[FD_NAME + 5 - 1] = 0;
		} else {
			strncpy(row, fd_list[i].name, FD_NAME - 1);
			row[FD_NAME - 1] = 0;
		}
		putcn8_asc(buf, W, 14, y + 4,
				i == fd_sel ? COL8_ffffff : COL8_000000, row);
	}

	/* name field */
	boxfill8(buf, W, COL8_c6c6c6, 8, 36 + FD_ROWS * FD_ROWH + 6,
			W - 9, 36 + FD_ROWS * FD_ROWH + 26);
	boxfill8(buf, W, COL8_ffffff, 12, 36 + FD_ROWS * FD_ROWH + 10,
			W - 13, 36 + FD_ROWS * FD_ROWH + 22);
	putcn8_asc(buf, W, 16, 36 + FD_ROWS * FD_ROWH + 12, COL8_000000, fd_name);

	/* buttons */
	{
		int by = H - 30;
		boxfill8(buf, W, COL8_C6C6C6, W - 180, by, W - 102, by + 22);
		boxfill8(buf, W, COL8_ffffff, W - 180, by, W - 102, by);
		boxfill8(buf, W, COL8_ffffff, W - 180, by, W - 180, by + 22);
		boxfill8(buf, W, COL8_848484, W - 179, by + 21, W - 103, by + 21);
		putcn8_asc(buf, W, W - 162, by + 6, COL8_000000, BTN_OK);

		boxfill8(buf, W, COL8_C6C6C6, W - 90, by, W - 12, by + 22);
		boxfill8(buf, W, COL8_ffffff, W - 90, by, W - 12, by);
		boxfill8(buf, W, COL8_ffffff, W - 90, by, W - 90, by + 22);
		boxfill8(buf, W, COL8_848484, W - 89, by + 21, W - 13, by + 21);
		putcn8_asc(buf, W, W - 72, by + 6, COL8_000000, BTN_CANC);
	}

	sheet_refresh(sht, 0, 0, W, H);
	return;
}

static void fd_task(struct SHEET *sht, int dummy, char *arg)
{
	struct TASK *task = task_now();
	int msg, x, y, i;
	int by = sht->bysize - 30;

	(void) dummy;
	(void) arg;
	task->cons = 0;

	fd_enum();
	fd_draw(sht);

	for (;;) {
		io_cli();
		if (fifo32_status(&task->fifo) == 0) {
			task_sleep(task);
			io_sti();
		} else {
			msg = fifo32_get(&task->fifo);
			io_sti();
			if (msg == MSG_CLICK) {
				io_cli();
				x = fifo32_get(&task->fifo);
				y = fifo32_get(&task->fifo);
				io_sti();

				if (y >= by && y <= by + 22) {
					if (x >= sht->bxsize - 180 && x <= sht->bxsize - 102) {
						if (fd_mode == 0) {
							fd_result = fd_do_open();
						} else {
							fd_result = fd_do_save();
						}
						gui_close_self(sht);
						return;
					}
					if (x >= sht->bxsize - 90 && x <= sht->bxsize - 12) {
						fd_result = 0;
						gui_close_self(sht);
						return;
					}
				}

				if (x >= 8 && x < sht->bxsize - 9 &&
				    y >= 36 && y < 36 + FD_ROWS * FD_ROWH) {
					i = (y - 36) / FD_ROWH;
					if (i >= 0 && i < fd_n) {
						fd_sel = i;
						if (fd_isdir(i)) {
							fd_enter_dir(i);
						} else {
							fd_pick_file(i);
						}
						fd_draw(sht);
					}
				}
			} else if (msg == MSG_CLOSE) {
				fd_result = 0;
				gui_close_self(sht);
				return;
			}
		}
	}
}

void ui_open_filedlg(int mode, char *doc, int doc_max, int *doc_len, const char *title)
{
	struct TASK *task;
	fd_mode = mode;
	fd_doc = doc;
	fd_doc_max = doc_max;
	fd_doc_len = doc_len;
	fd_dir = f32_root();
	fd_sel = 0;
	fd_name[0] = 0;
	fd_result = -1;
	if (mode == 1) {
		strncpy(fd_name, "NOTES.TXT", FD_NAME - 1);
		fd_name[FD_NAME - 1] = 0;
	}
	gui_open((int) &fd_task, (char *) title, FD_W, FD_H, 0, 0, &task);
	return;
}
