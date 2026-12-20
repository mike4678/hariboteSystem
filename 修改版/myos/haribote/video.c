/* video.c : 显示后端抽象层（跨虚拟机 / 跨真机各家显卡）
 *
 * 目标：桌面与窗口合成只面对统一后端接口，具体由哪个显卡后端出帧缓冲，
 *      在启动探测时按 PCI 显示类(class 0x03)匹配后端表。
 *
 * 后端分层：
 *   VIDEO_BE_VBE     BIOS VBE(VESA) LFB 兜底 —— 所有虚拟机/真机最大公约数，默认回退。
 *   VIDEO_BE_BOCHS   Bochs BGA（QEMU -vga std，PCI 0x1234:0x1111）。
 *   VIDEO_BE_VMWARE  VMware SVGA II（PCI 0x15ad:0x0405 / 旧 0x0710）。
 *   VIDEO_BE_QXL     QXL（PCI 0x1b36:0x000d，预留）。
 *   VIDEO_BE_VIRTIO  virtio-gpu（PCI 0x1af4:0x1050，预留）。
 *   VIDEO_BE_NATIVE  真机原生显卡（AMD 0x1002 / NVIDIA 0x10de / Intel 0x8086），
 *                    长期项：需 MMU/MMIO 成熟 + 厂商手册/开源栈移植，当前仅占位登记。
 *
 * 现状：内核未分页（GDT 全段 RW32，线性=物理），MMIO 帧缓冲可直接解引用。
 *      SVGA II 后端完成探测握手、寄存器读取与 32bpp 模式配置；帧缓冲地址/行距
 *      登记进 g_video。握手失败一律回退 VBE 兜底，不破坏现有 QEMU 显示。
 */
#include "bootpack.h"
#include <stdio.h>
#include <string.h>

enum {
	VIDEO_BE_NONE = 0,
	VIDEO_BE_VBE,
	VIDEO_BE_BOCHS,
	VIDEO_BE_VMWARE,
	VIDEO_BE_QXL,
	VIDEO_BE_VIRTIO,
	VIDEO_BE_NATIVE
};

struct VIDEO_INFO {
	int be;				/* VIDEO_BE_* */
	unsigned int gpu_id;	/* PCI VID:DID */
	unsigned int bsf;
	int w, h, bpp, pitch;
	unsigned char *fb;
};

/* ---- SVGA II 寄存器 / 命令（OSDev Wiki / vmwgfx svga_reg.h） ---- */
#define SVGA_REG_ID          0
#define SVGA_REG_ENABLE      1
#define SVGA_REG_WIDTH       2
#define SVGA_REG_HEIGHT      3
#define SVGA_REG_BPP         7
#define SVGA_REG_FB_START    13
#define SVGA_REG_FB_OFFSET  14
#define SVGA_REG_VRAM_SIZE  15
#define SVGA_REG_FB_SIZE     16
#define SVGA_REG_CAPS        17
#define SVGA_REG_FIFO_START  18
#define SVGA_REG_FIFO_SIZE   19
#define SVGA_REG_CONFIG_DONE 20
#define SVGA_REG_SYNC        21
#define SVGA_REG_BUSY        22

#define SVGA_CMD_UPDATE      1
#define SVGA_FIFO_REGS       293

static struct VIDEO_INFO g_video;

/* SVGA II 私有状态 */
static unsigned int g_svga_port;			/* I/O 基址（BAR0 解析） */
static volatile unsigned int *g_svga_fifo;	/* FIFO MMIO 基址 */
static unsigned int g_svga_fb_start, g_svga_fb_off, g_svga_fb_size, g_svga_caps;
static unsigned int g_svga_bar1, g_svga_bar2;	/* FB / FIFO MMIO 基址（诊断） */
static unsigned int g_svga_bar0, g_svga_id, g_svga_port_dbg;	/* 失败现场诊断 */

/* bus0 PCI 配置空间读写 */
static unsigned int pci_cfg_rd(unsigned int bsf, int off)
{
	io_out32(0x0cf8, 0x80000000U | (bsf & 0xffff00) | ((bsf & 0xff) << 8) | (off & 0xfc));
	return io_in32(0x0cfc);
}

static void pci_cfg_wr(unsigned int bsf, int off, unsigned int v)
{
	io_out32(0x0cf8, 0x80000000U | (bsf & 0xffff00) | ((bsf & 0xff) << 8) | (off & 0xfc));
	io_out32(0x0cfc, v);
}

static void svga_reg_wr(int idx, unsigned int v)
{
	io_out32(g_svga_port + 0, (unsigned int) idx);	/* INDEX  */
	io_out32(g_svga_port + 1, v);			/* VALUE  */
}

static unsigned int svga_reg_rd(int idx)
{
	io_out32(g_svga_port + 0, (unsigned int) idx);
	return io_in32(g_svga_port + 1);
}

/* 探测 + 握手 + 初始化 FIFO；成功返回 1，失败返回 0（回退 VBE） */
static int svga_probe(unsigned int bsf)
{
	unsigned int bar0, cmd, id, fifo_size;

	/* command 置 内存空间 / I/O / bus master（0x7） */
	cmd = pci_cfg_rd(bsf, 0x04);
	pci_cfg_wr(bsf, 0x04, cmd | 0x7);

	bar0 = pci_cfg_rd(bsf, 0x10);
	g_svga_bar0 = bar0;
	if ((bar0 & 0x1) == 0) {			/* BAR0 必须是 I/O 空间（bit0=1） */
		return 0;
	}
	/* 规范：SVGA_PORT_BASE = BAR0 - 1（bar0=0x1071 → 0x1070，与 vMX IOSpace 一致） */
	g_svga_port = bar0 - 1;
	g_svga_port_dbg = g_svga_port;

	g_svga_bar1 = pci_cfg_rd(bsf, 0x14);	/* FB MMIO */
	g_svga_bar2 = pci_cfg_rd(bsf, 0x18);	/* FIFO MMIO */

	/* 握手：协商规格 ID 0x90000002，读回校验 */
	svga_reg_wr(SVGA_REG_ID, 0x90000002U);
	id = svga_reg_rd(SVGA_REG_ID);
	g_svga_id = id;
	if (id != 0x90000002U) {
		return 0;
	}

	g_svga_fb_start = svga_reg_rd(SVGA_REG_FB_START);
	g_svga_fb_off   = svga_reg_rd(SVGA_REG_FB_OFFSET);
	g_svga_fb_size  = svga_reg_rd(SVGA_REG_FB_SIZE);
	g_svga_caps     = svga_reg_rd(SVGA_REG_CAPS);
	fifo_size       = svga_reg_rd(SVGA_REG_FIFO_SIZE);
	/* 寄存器读回异常（0 或等于握手 ID）时给兜底尺寸，避免 FIFO MAX 写成非法值 */
	if (fifo_size == 0 || fifo_size == 0x90000002U) {
		fifo_size = 8 * 1024 * 1024;
	}
	{
		unsigned int fifo_start = svga_reg_rd(SVGA_REG_FIFO_START);

		/* FIFO MMIO 基址：优先寄存器 FIFO_START；读回异常（0 或等于握手 ID）时回退 BAR2。
		 * 未分页线性=物理，直接解引用。 */
		if (fifo_start == 0 || fifo_start == 0x90000002U) {
			g_svga_fifo = (volatile unsigned int *) (g_svga_bar2 & ~0xfU);
		} else {
			g_svga_fifo = (volatile unsigned int *) fifo_start;
		}
	}

	/* FIFO 初始化：MIN/NEXT_CMD/STOP 指向 293 个 32 位寄存器之后，MAX=FIFO 大小 */
	{
		unsigned int regs = SVGA_FIFO_REGS * 4;
		g_svga_fifo[0] = regs;		/* MIN      */
		g_svga_fifo[2] = regs;		/* NEXT_CMD */
		g_svga_fifo[3] = regs;		/* STOP     */
		g_svga_fifo[1] = fifo_size;	/* MAX      */
	}
	svga_reg_wr(SVGA_REG_CONFIG_DONE, 1);

	return 1;
}

/* 配置 32bpp 模式；成功后 g_video.fb/pitch/bpp 指向 SVGA 帧缓冲 */
static void svga_set_mode(int w, int h)
{
	unsigned int fb_base;

	svga_reg_wr(SVGA_REG_WIDTH, (unsigned int) w);
	svga_reg_wr(SVGA_REG_HEIGHT, (unsigned int) h);
	svga_reg_wr(SVGA_REG_BPP, 32);
	g_svga_fb_off = svga_reg_rd(SVGA_REG_FB_OFFSET);
	svga_reg_wr(SVGA_REG_ENABLE, 1);

	/* FB 物理基址：优先寄存器 FB_START；读回异常（0 或握手 ID）时回退 BAR1。 */
	if (g_svga_fb_start == 0 || g_svga_fb_start == 0x90000002U) {
		fb_base = g_svga_bar1 & ~0xfU;
	} else {
		fb_base = g_svga_fb_start;
	}
	g_video.fb   = (unsigned char *) (fb_base + g_svga_fb_off);
	g_video.w    = w;
	g_video.h    = h;
	g_video.bpp  = 32;
	g_video.pitch = g_video.w * g_video.bpp / 8;
}

/* 脏矩形刷新：提交 UPDATE 命令并 SYNC（供绘制层刷帧调用） */
void svga_flush(int x, int y, int w, int h)
{
	unsigned int n;

	if (g_svga_fifo == 0) {
		return;
	}
	n = g_svga_fifo[2];			/* NEXT_CMD（字节偏移） */
	g_svga_fifo[n / 4] = SVGA_CMD_UPDATE; n += 4;
	g_svga_fifo[n / 4] = (unsigned int) x; n += 4;
	g_svga_fifo[n / 4] = (unsigned int) y; n += 4;
	g_svga_fifo[n / 4] = (unsigned int) w; n += 4;
	g_svga_fifo[n / 4] = (unsigned int) h; n += 4;
	g_svga_fifo[2] = n;
	svga_reg_wr(SVGA_REG_SYNC, 1);
}

static char *be_name(int be)
{
	switch (be) {
	case VIDEO_BE_VBE:	return "BIOS-VBE(LFB)";
	case VIDEO_BE_BOCHS:	return "Bochs-BGA";
	case VIDEO_BE_VMWARE:	return "VMware-SVGA-II";
	case VIDEO_BE_QXL:	return "QXL";
	case VIDEO_BE_VIRTIO:	return "virtio-gpu";
	case VIDEO_BE_NATIVE:	return "Native-GPU";
	}
	return "None";
}

/* 按 PCI VID:DID 归类后端；未命中按 VBE 兜底 */
static int be_from_id(unsigned int id)
{
	unsigned int vid = id & 0xffff;
	unsigned int did = (id >> 16) & 0xffff;

	switch (vid) {
	case 0x1234:
		if (did == 0x1111) return VIDEO_BE_BOCHS;
		break;
	case 0x15ad:
		if (did == 0x0405 || did == 0x0710) return VIDEO_BE_VMWARE;
		break;
	case 0x1b36:
		if (did == 0x000d) return VIDEO_BE_QXL;
		break;
	case 0x1af4:
		if (did == 0x1050) return VIDEO_BE_VIRTIO;
		break;
	case 0x1002:	/* AMD/ATI 原生 */
	case 0x10de:	/* NVIDIA 原生 */
	case 0x8086:	/* Intel 核显原生（按 class 0x03 过滤） */
		return VIDEO_BE_NATIVE;
	}
	return VIDEO_BE_VBE;
}

void video_init(void)
{
	struct BOOTINFO *binfo = (struct BOOTINFO *) ADR_BOOTINFO;
	int i, n = pci_count();
	unsigned int id, cls, bsf;
	char s[128];

	memset(&g_video, 0, sizeof(g_video));
	g_video.be = VIDEO_BE_VBE;
	g_video.w = binfo->scrnx;
	g_video.h = binfo->scrny;
	g_video.bpp = 32;			/* 绘制层按 32bpp；后端实际色待各后端校验 */
	g_video.pitch = g_video.w * g_video.bpp / 8;
	g_video.fb = binfo->vram;

	for (i = 0; i < n; i++) {
		if (pci_get(i, &id, &cls, &bsf) != 0) {
			continue;
		}
		if (((cls >> 24) & 0xff) != 0x03) {	/* 只看显示控制器 */
			continue;
		}
		g_video.gpu_id = id;
		g_video.bsf = bsf;
		g_video.be = be_from_id(id);
		break;
	}

	/* VMware SVGA II：探测握手成功则切 32bpp 帧缓冲；失败回退 VBE */
	if (g_video.be == VIDEO_BE_VMWARE) {
		if (svga_probe(bsf) != 0) {
			svga_set_mode(g_video.w, g_video.h);
			binfo->vram = g_video.fb;	/* 绘制层切到后端帧缓冲 */
		} else {
			g_video.be = VIDEO_BE_VBE;	/* 握手失败：保留 VBE 兜底 */
		}
	}

	sprintf(s, "VIDEO backend=%s gpu=%04x:%04x %dx%d bpp=%d fb=%08x\r\n",
		be_name(g_video.be), g_video.gpu_id & 0xffff,
		(g_video.gpu_id >> 16) & 0xffff, g_video.w, g_video.h,
		g_video.bpp, (unsigned int) g_video.fb);
	ndbg(s);
	if (g_video.be == VIDEO_BE_VMWARE) {
		sprintf(s, "SVGA port=%04x bar1=%08x bar2=%08x fb=%08x/%08x caps=%08x\r\n",
			g_svga_port, g_svga_bar1, g_svga_bar2, g_svga_fb_start,
			g_svga_fb_off, g_svga_caps);
		ndbg(s);
	} else if (g_svga_bar0 != 0) {
		sprintf(s, "SVGA fallback bar0=%08x port=%04x id=%08x bar1=%08x bar2=%08x\r\n",
			g_svga_bar0, g_svga_port_dbg, g_svga_id, g_svga_bar1, g_svga_bar2);
		ndbg(s);
	}
	return;
}

struct VIDEO_INFO *video_info(void)
{
	return &g_video;
}

char *video_be_name(int be)
{
	return be_name(be);
}
