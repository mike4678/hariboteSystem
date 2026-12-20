/* dwm_proto.h : DWM（Desktop Window Manager）内核 <-> dwm.exe 共享协议
 *
 * 设计要点
 *   - 界面像素的"表面"（surface）全部由 dwm.exe 从自己的数据段里分配，内核只持有
 *     线性地址做窗口元数据/命中测试，不再自己申请窗口缓冲。
 *   - 所有 GDI 绘制（填充/线/圆/圆弧/渐变/文字/合成）都以命令形式投给 dwm.exe，
 *     由 dwm.exe 在自己的表面内存里栅格化；内核 graphc 层退化为命令客户端。
 *   - 帧合成（图层叠放 + Aero 阴影/玻璃/圆角/淡入）同样在 dwm.exe 内完成，
 *     最终把脏矩形 Present 给内核，内核只做最后一次"显存拷贝 + 后端刷新"。
 *   - 共享头 DWMHDR 位于 dwm 堆起始处（偏移 0），内核线性可写、dwm 直接读。
 */
#ifndef _DWM_PROTO_H_
#define _DWM_PROTO_H_

#define DWM_MAGIC		0x44574D44	/* "DWMD" */
#define DWM_VERSION		0x0102

#define DWM_NSURF		96			/* 表面（图层）上限 */
#define DWM_TEXTMAX		60			/* 单条文本命令最大字节数 */

/* 共享头 / 字模 / 表面池在 dwm 堆内的固定偏移 */
#define DWM_HDR_OFF		0x00000
#define DWM_HDR_SIZE	0x02000
#define DWM_HANKAKU_OFF	0x02000		/* 8x16 ASCII 字模 4096B */
#define DWM_HANKAKU_SIZE 4096
#define DWM_CNKEY_OFF	0x03000		/* GB2312 键表 408*2 */
#define DWM_CNDATA_OFF	0x03400		/* GB2312 字模 408*32 */
#define DWM_HZK_OFF		0x08000		/* 磁盘 HZK16 全字库（存在时上传，261696B） */
#define DWM_HZK_SIZE	261696
#define DWM_ARENA_OFF	0x80000		/* 表面池起始（512KB 之后） */

/* hdr->effect 位 */
#define DWMF_SHADOW		1
#define DWMF_GLASS		2
#define DWMF_ROUND		4
#define DWMF_FADE		8
#define DWMF_ALL		15

/* 命令码 */
enum {
	DWMC_NOP = 0,
	DWMC_FILL,		/* 实心矩形 */
	DWMC_PIXEL,		/* 单像素（n=xor） */
	DWMC_HLINE,		/* 水平线（x0..x1, y0） */
	DWMC_LINE,		/* 任意直线（n=线宽） */
	DWMC_RECT,		/* 矩形边框 */
	DWMC_ROUND,		/* 圆角矩形边框（n=半径） */
	DWMC_CIRCLE,	/* 圆（x1=fill, c0=pen, c1=brush） */
	DWMC_ELLIPSE,	/* 椭圆（x1=rx, y1=ry, n=fill） */
	DWMC_POLY,		/* 多边形（n=点数，点坐标在 text 里按 short 存放） */
	DWMC_GRADV,		/* 垂直渐变 */
	DWMC_TEXT,		/* 文本（GBK/ASCII 混排，n=字节数） */
	DWMC_PRESENT,	/* 合成并输出脏矩形（屏幕坐标） */
	DWMC_WALLPAPER,	/* 壁纸（n=样式，c0/c1 备用色） */
	DWMC_MARK,		/* 栅栏 */
	DWMC_SETMODE,	/* 分辨率变化后重新取 scr_w/scr_h/front_off */
	DWMC_TITLE		/* 窗口标题栏（n=激活标志, x1=标题字节数, text=标题） */
};

struct DWMCMD {
	int op;
	int sid;
	int x0, y0, x1, y1;
	int c0, c1;
	int n;
	int cx0, cy0, cx1, cy1;		/* 裁剪矩形（表面坐标） */
	char text[DWM_TEXTMAX];
};

struct DWMHDR {
	unsigned int magic;
	unsigned int version;
	unsigned int heap_off;
	unsigned int heap_size;
	unsigned int scr_w, scr_h;
	unsigned int front_off;
	unsigned int frames;		/* 已合成帧数（统计） */
	int tick;					/* 内核 100Hz 节拍（动画用） */
	int effect;					/* DWMF_* 组合 */
	int active;
	int pad0, pad1, pad2;
	/* 表面表（sid 0..DWM_NSURF-1） */
	int s_off[DWM_NSURF];		/* 表面在堆内的偏移，-1=空 */
	int s_w[DWM_NSURF];
	int s_h[DWM_NSURF];
	int s_inv[DWM_NSURF];		/* 透明色，-1=不透明 */
	int l_z[DWM_NSURF];			/* 图层高度，-1=隐藏 */
	int l_x[DWM_NSURF];			/* 屏幕坐标 */
	int l_y[DWM_NSURF];
	int l_win[DWM_NSURF];		/* 1 = 顶层窗口（参与阴影/玻璃/圆角） */
	int l_anim[DWM_NSURF];		/* 淡入起始 tick，0=不参与 */
};

#endif

