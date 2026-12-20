/* ime.c : 输入法内核支持（ctfmon 风格）
 *
 * 提供拼音 -> GBK 汉字候选查询。候选表由 tools/mkime.py 生成（ime_tab.c）。
 * 组字状态机在 console.c 里，因为它要直接往命令行缓冲区插图。
 */

#include "bootpack.h"

int ime_on = 0;

void ime_toggle(void)
{
	ime_on = (ime_on == 0) ? 1 : 0;
	return;
}

/* 精确匹配 pinyin，最多返回 max 个候选 GBK 码，返回个数 */
int ime_cands(const char *py, unsigned short *out, int max)
{
	int i, k, n;

	n = 0;
	if (py[0] == 0 || max <= 0) {
		return 0;
	}
	for (i = 0; i < ime_tab_n; i++) {
		if (n >= max) {
			break;
		}
		for (k = 0; py[k] != 0; k++) {
			if (ime_tab[i].py[k] != py[k]) {
				break;
			}
		}
		if (py[k] == 0 && ime_tab[i].py[k] == 0) {
			out[n] = ime_tab[i].gb;
			n++;
		}
	}
	return n;
}
