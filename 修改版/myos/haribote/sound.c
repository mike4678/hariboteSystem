/* MyOS 10.0 : 声卡驱动 —— Sound Blaster 16 (0x220) + 8237 DMA + WAV(PCM) 播放
 * 全部转换成 16bit 立体声，用 16 位 DMA 通道 5 输出；软件音量（写入前缩放）。 */
#include "bootpack.h"

#define SB_BASE		0x220
#define SND_SEGF	15000			/* 每段帧数（60000 字节） */

static int sb_ok = 0;
static int snd_vol = 70;			/* 0..100 */
static int snd_mute = 0;
static unsigned char *snd_mem = 0;	/* 64KB 对齐的 DMA 缓冲 */
static int snd_rate = 0;
static int snd_playing = 0;

static void snd_wait(int ms)
{
	/* 100Hz tick: one tick = 10ms; wait on timer tick and release CPU via hlt */
	int t0, target;
	if (ms < 1) ms = 1;
	target = (ms + 9) / 10;
	t0 = tick10_get();
	while (tick10_get() - t0 < target) {
		io_sti();
		io_hlt();
	}
	return;
}

int sound_ready(void)
{
	return sb_ok;
}

int sound_get_vol(void)
{
	return snd_vol;
}

void sound_set_vol(int v)
{
	if (v < 0) {
		v = 0;
	}
	if (v > 100) {
		v = 100;
	}
	snd_vol = v;
	return;
}

int sound_get_mute(void)
{
	return snd_mute;
}

void sound_set_mute(int m)
{
	snd_mute = (m != 0);
	return;
}

/* ---------------- DSP 基本读写 ---------------- */
static void dsp_wr(int v)
{
	int i;
	for (i = 0; i < 100000; i++) {
		if ((io_in8(SB_BASE + 0xc) & 0x80) == 0) {
			break;
		}
	}
	io_out8(SB_BASE + 0xc, v);
	return;
}

static int dsp_rd(void)
{
	int i;
	for (i = 0; i < 200000; i++) {
		if ((io_in8(SB_BASE + 0xe) & 0x80) != 0) {
			break;
		}
	}
	return io_in8(SB_BASE + 0xa);
}

/* ---------------- 复位 DSP ---------------- */
static int sb_reset(void)
{
	int i;

	io_out8(SB_BASE + 0x6, 1);
	for (i = 0; i < 20000; i++) {
		io_in8(SB_BASE + 0x6);
	}
	io_out8(SB_BASE + 0x6, 0);
	for (i = 0; i < 200000; i++) {
		if ((io_in8(SB_BASE + 0xe) & 0x80) != 0) {
			if (io_in8(SB_BASE + 0xa) == 0xaa) {
				return 1;
			}
		}
	}
	return 0;
}

/* ---------------- 16 位 DMA 通道 5 ---------------- */
static void dma5_setup(unsigned int addr, int len)
{
	int n;

	io_out8(0xd4, 0x01);					/* 屏蔽 ch5 */
	io_out8(0xd8, 0x00);					/* 清 FF */
	io_out8(0xd6, 0x49);					/* 单次传送 / 读内存 / 地址递增 */
	addr = addr & 0x00ffffff;
	io_out8(0xc4, (addr >> 1) & 0xff);
	io_out8(0xc4, (addr >> 9) & 0xff);
	io_out8(0x8b, (addr >> 16) & 0xff);		/* 页寄存器 */
	n = len / 2;
	io_out8(0xc6, (n - 1) & 0xff);
	io_out8(0xc6, ((n - 1) >> 8) & 0xff);
	io_out8(0xd4, 0x00);					/* 解除屏蔽 */
	return;
}

static void sb_rate(int rate)
{
	dsp_wr(0x41);
	dsp_wr((rate >> 8) & 0xff);
	dsp_wr(rate & 0xff);
	return;
}

/* 启动一段 16bit 立体声播放（len 字节） */
static void sb_play_seg(unsigned int addr, int len)
{
	dsp_wr(0xd1);							/* 开喇叭 */
	dma5_setup(addr, len);
	sb_rate(snd_rate);
	dsp_wr(0xb0);							/* 16bit DMA 输出 */
	dsp_wr(0x30);							/* 立体声 */
	dsp_wr(((len / 4) - 1) & 0xff);
	dsp_wr((((len / 4) - 1) >> 8) & 0xff);
	return;
}

/* ---------------- 初始化 ---------------- */
int sound_init(struct MEMMAN *memman)
{
	unsigned int p;
	unsigned char *m;
	int i;

	sb_ok = 0;
	snd_mem = 0;
	if (sb_reset() == 0) {
		return 0;
	}
	p = memman_alloc_4k(memman, 0x20000 + 0x10000);
	if (p == 0) {
		return 0;
	}
	m = (unsigned char *) (p & 0xffff0000);
	if (((unsigned int) m) < p) {
		m += 0x10000;
	}
	snd_mem = m;
	/* 16bit DMA 不能跨 64KB 边界：整块 64KB 对齐 */
	for (i = 0; i < 64; i++) {
		snd_mem[i * 1024] = 0;
	}
	if ((unsigned int) snd_mem & 0xffff) {
		snd_mem = (unsigned char *) (((unsigned int) snd_mem + 0xffff) & 0xffff0000);
	}
	dsp_wr(0xd1);
	dsp_wr(0xe1);							/* 拿版本号 */
	dsp_wr(0xe1);
	sb_ok = 1;
	return 1;
}

/* ---------------- 简单蜂鸣（方波） ---------------- */
void sound_beep(int freq, int ms)
{
	int i, n, amp, half;
	unsigned char *m;
	int frames;

	if (sb_ok == 0 || snd_mem == 0) {
		return;
	}
	if (freq < 100) {
		freq = 100;
	}
	if (freq > 8000) {
		freq = 8000;
	}
	frames = 22050 * ms / 1000;
	if (frames > SND_SEGF) {
		frames = SND_SEGF;
	}
	m = snd_mem;
	half = 22050 / (freq * 2);
	if (half < 1) {
		half = 1;
	}
	amp = 6000 * snd_vol / 100;
	for (i = 0; i < frames; i++) {
		n = ((i / half) & 1) ? -amp : amp;
		m[i * 4 + 0] = n & 0xff;
		m[i * 4 + 1] = (n >> 8) & 0xff;
		m[i * 4 + 2] = n & 0xff;
		m[i * 4 + 3] = (n >> 8) & 0xff;
	}
	snd_rate = 22050;
	sb_play_seg((unsigned int) m, frames * 4);
	for (i = 0; i < frames / 220 + 20; i++) {
		snd_wait(10);
	}
	return;
}

/* ---------------- WAV 播放 ---------------- */
static int rd32(unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

static int rd16(unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

int sound_play_wav(unsigned char *w, int len, char *msg, int msz)
{
	int p, bits = 0, ch = 0, rate = 0, dstart = 0, dlen = 0;
	int frames, done, seg, i, k, amp, v;
	unsigned char *d, *m;
	int step;

	if (msg != 0 && msz > 0) {
		msg[0] = 0;
	}
	if (sb_ok == 0 || snd_mem == 0) {
		if (msg != 0) {
			uicat(msg, "sound card not ready");
		}
		return 0;
	}
	if (len < 44 || w[0] != 'R' || w[1] != 'I' || w[2] != 'F' || w[3] != 'F' ||
			w[8] != 'W' || w[9] != 'A' || w[10] != 'V' || w[11] != 'E') {
		if (msg != 0) {
			uicat(msg, "not a WAV file");
		}
		return 0;
	}
	/* 遍历 chunk */
	p = 12;
	while (p + 8 <= len) {
		int csz = rd32(w + p + 4);
		if (w[p] == 'f' && w[p + 1] == 'm' && w[p + 2] == 't' && w[p + 3] == ' ') {
			ch = rd16(w + p + 10);
			rate = rd32(w + p + 12);
			bits = rd16(w + p + 22);
		} else if (w[p] == 'd' && w[p + 1] == 'a' && w[p + 2] == 't' && w[p + 3] == 'a') {
			dstart = p + 8;
			dlen = csz;
			if (dstart + dlen > len) {
				dlen = len - dstart;
			}
			break;
		}
		if (csz < 0) {
			break;
		}
		p += 8 + csz + (csz & 1);
	}
	if (dlen <= 0 || bits == 0 || ch == 0 || rate == 0) {
		if (msg != 0) {
			uicat(msg, "bad WAV format");
		}
		return 0;
	}
	if (rate < 4000) {
		rate = 4000;
	}
	if (rate > 44100) {
		rate = 44100;
	}
	snd_rate = rate;
	step = bits / 8 * ch;					/* 每帧字节数 */
	frames = dlen / step;
	done = 0;
	snd_playing = 1;
	while (done < frames) {
		seg = frames - done;
		if (seg > SND_SEGF) {
			seg = SND_SEGF;
		}
		d = w + dstart + done * step;
		m = snd_mem;
		amp = snd_mute ? 0 : snd_vol;
		for (i = 0; i < seg; i++) {
			if (bits == 8) {
				/* 8bit 无符号 → 16bit 有符号 */
				v = (d[i * ch] - 128) * 256;
				if (ch >= 2) {
					k = (d[i * ch + 1] - 128) * 256;
				} else {
					k = v;
				}
			} else {
				v = (short) rd16(d + i * step);
				if (ch >= 2) {
					k = (short) rd16(d + i * step + 2);
				} else {
					k = v;
				}
			}
			v = v * amp / 100;
			k = k * amp / 100;
			m[i * 4 + 0] = v & 0xff;
			m[i * 4 + 1] = (v >> 8) & 0xff;
			m[i * 4 + 2] = k & 0xff;
			m[i * 4 + 3] = (k >> 8) & 0xff;
		}
		sb_play_seg((unsigned int) m, seg * 4);
		snd_wait(seg * 1000 / rate + 5);
		done += seg;
	}
	snd_playing = 0;
	if (msg != 0) {
		uicat(msg, "played");
	}
	return 1;
}
