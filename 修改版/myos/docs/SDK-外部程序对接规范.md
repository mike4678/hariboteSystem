# MyOS 外部程序 SDK 对接规范（#35）

> 适用范围：基于本工程源码编译的 MyOS 内核，开发可在系统内运行的外部应用程序。
> 当前外部程序为 **flat 映像（HariBin 格式，文件后缀统一为 `.EXE`）**，32 位保护模式用户态任务，通过 `INT 0x40` 系统调用与内核交互。
> 本文随工程现状维护；标注「已知限制」的条目在对应底层能力补齐前不可用。

---

## 1. 基本模型

- **入口函数**：`void HariMain(void);`，程序从这里开始执行。
- **退出**：调用 `api_end()`，结束当前任务并关闭窗口。
- **运行环境**：每个外部程序占用一个用户态任务；任务消息经任务 FIFO 投递（键盘、定时器、窗口关闭等）。
- **调用约定**：参数经栈传递，系统调用号在 `EDX`，返回值在 `EAX`；上层已由 `apilib` 封装为 C 函数，应用直接调用 C API 即可。

## 2. 目录与构建

### 2.1 目录约定

| 路径 | 内容 |
|---|---|
| `E:\OSDev\myos\<app>\` | 单个外部程序源码目录（`.c`、`Makefile`、构建产物 `.exe`） |
| `E:\OSDev\myos\apilib\` | 系统调用封装库（`apilib.lib` + `api0xx.nas`） |
| `E:\OSDev\myos\apilib.h` | 对外 API 头文件（应用 `#include "apilib.h"`） |
| `E:\OSDev\myos\app_make.txt` | 公共构建规则（编译/汇编/链接/打包链路） |
| `E:\OSDev\myos\tools\mkdisk.py` | 把 `.exe` 与内核一并写入磁盘镜像（`FILES` 清单） |

### 2.2 最小 Makefile（参照 `a/Makefile`）

```make
APP      = <app名>
STACK    = 1k
MALLOC   = 0k

include ../app_make.txt

$(APP).exe : $(APP).org Makefile
	$(COPY) $(APP).org $(APP).exe
```

- `STACK`：任务栈大小（如 `1k`、`2k`）。
- `MALLOC`：堆预留；`0k` 表示运行时按需 `api_malloc`。
- 构建链路：`cc1` → `gas2nask` → `nask` → `obj2bim` → `bim2hrb` → `bim2bin`，产出 `.exe`。

### 2.3 加入磁盘镜像

在 `tools/mkdisk.py` 的 `FILES` 列表追加一行：

```python
("APPNAME.EXE", "<app>/<app>.exe"),
```

文件名受 **FAT32 8.3 短名**限制（见已知限制）。

### 2.4 从系统内启动

- 开始菜单 → 运行，输入程序名（`.exe` 可省略后缀，内核 `cmd_app` 会补 `.EXE` 再查找）。
- 控制台输入程序名直接执行。
- 程序入参经 `api_cmdline` 读取。

## 3. API 一览

> 编号对应 `apilib/api0xx.nas` 的系统调用号；签名取自 `apilib.h`。

### 3.1 文本输出与退出

| 号 | 函数签名 | 说明 |
|---|---|---|
| 1 | `void api_putchar(int c);` | 向程序输出写一个字符 |
| 2 | `void api_putstr0(char *s);` | 写以 `\0` 结尾的字符串 |
| 3 | `void api_putstr1(char *s, int l);` | 写指定长度的字符串 |
| 4 | `void api_end(void);` | 结束任务、退出程序 |

### 3.2 窗口绘制

| 号 | 函数签名 | 说明 |
|---|---|---|
| 5 | `int api_openwin(char *buf, int xsiz, int ysiz, int col_inv, char *title);` | 打开窗口，返回窗口句柄；`buf` 为窗口后备缓冲，`xsiz/ysiz` 为像素尺寸，`col_inv` 为透明色，`title` 为标题 |
| 6 | `void api_putstrwin(int win, int x, int y, int col, int len, char *str);` | 在窗口指定位置写文本 |
| 7 | `void api_boxfilwin(int win, int x0, int y0, int x1, int y1, int col);` | 填充矩形区域 |
| 11 | `void api_point(int win, int x, int y, int col);` | 画单点 |
| 12 | `void api_refreshwin(int win, int x0, int y0, int x1, int y1);` | 刷新指定区域到屏幕 |
| 13 | `void api_linewin(int win, int x0, int y0, int x1, int y1, int col);` | 画线 |
| 14 | `void api_closewin(int win);` | 关闭窗口 |

### 3.3 内存

| 号 | 函数签名 | 说明 |
|---|---|---|
| 8 | `void api_initmalloc(void);` | 初始化任务堆 |
| 9 | `char *api_malloc(int size);` | 分配 `size` 字节，失败返回 0 |
| 10 | `void api_free(char *addr, int size);` | 释放已分配内存 |

### 3.4 输入与定时

| 号 | 函数签名 | 说明 |
|---|---|---|
| 15 | `int api_getkey(int mode);` | 取按键；`mode=1` 阻塞等待；返回扫描码/字符。当前**仅键盘**，无鼠标输入 |
| 16 | `int api_alloctimer(void);` | 分配一个定时器 |
| 17 | `void api_inittimer(int timer, int data);` | 绑定定时器与消息码 `data`（随任务 FIFO 返回） |
| 18 | `void api_settimer(int timer, int time);` | 设置定时周期（毫秒）；`time=0` 停止 |
| 19 | `void api_freetimer(int timer);` | 释放定时器 |
| 20 | `void api_beep(int tone);` | 蜂鸣/音调输出 |

### 3.5 文件与环境

| 号 | 函数签名 | 说明 |
|---|---|---|
| 21 | `int api_fopen(char *fname);` | 打开磁盘文件，返回句柄 |
| 22 | `void api_fclose(int fhandle);` | 关闭文件 |
| 23 | `void api_fseek(int fhandle, int offset, int mode);` | 移动文件指针 |
| 24 | `int api_fsize(int fhandle, int mode);` | 取文件大小 |
| 25 | `int api_fread(char *buf, int maxsize, int fhandle);` | 读文件到缓冲，返回实际字节数 |
| 26 | `int api_cmdline(char *buf, int maxsize);` | 读取启动命令行参数 |
| 27 | `int api_getlang(void);` | 取当前语言模式（0 中文 / 1 英文，以内核定义为准） |
| 28 | `int api_mouse_x(void);` | 取鼠标当前屏幕 X 坐标 |
| 29 | `int api_mouse_y(void);` | 取鼠标当前屏幕 Y 坐标 |
| 30 | `int api_mouse_btn(void);` | 取鼠标按键位掩码：位 0 左键、位 1 右键、位 2 中键（只读状态） |
| 31 | `int api_fwrite(char *fname, char *buf, int size);` | 覆盖写文件：先 find→delete→`create_path` 写回；返回 0/负数 |
| 32 | `int api_getmsg(void);` | 原样取 task FIFO 一条消息（不减 256），阻塞；`<256` 的内部码循环丢弃。消息码：`0x2000` 左键点击（坐标见 28/29）、`0x2001` 拖拽、`0x2004` 右键、`0x1048/0x1050/0x104b/0x104d` 方向键、`256+字符` |

## 4. 典型结构（参照 `invader.c` / `calc.c`）

```c
#include "apilib.h"

void HariMain(void)
{
	char winbuf[336 * 261];
	int win = api_openwin(winbuf, 336, 261, -1, "my app");
	int timer = api_alloctimer();
	api_inittimer(timer, 128);

	for (;;) {
		int key = api_getkey(1);
		if (key == 0x1b) {          /* Esc 退出 */
			break;
		}
		/* 按键 / 绘制 / 刷新 … */
	}

	api_end();
}
```

## 5. 现有示例程序

| 目录 | 说明 |
|---|---|
| `a/` | 最小示例（命令行输出） |
| `calc/` | 表达式计算器 |
| `invader/` | 太空侵略者（键盘 4/6/空格/回车） |
| `bball/` | 弹球 |
| `sosu/`、`sosu2/`、`sosu3/` | 质数枚举系列 |
| `star1/`、`stars/`、`stars2/`、`lines/`、`walk/`、`noodle/`、`color/`、`color2/` | 图形/动画示例 |
| `winhelo/`、`winhelo2/`、`winhelo3/` | 窗口程序示例 |
| `tview/`、`gview/`、`type/`、`iroha/`、`chklang/`、`notrec/` | 文本/语言相关示例 |
| `mmlplay/`、`beepdown/` | 音调/MML 播放 |

## 6. 已知限制（待底层补齐）

1. **无鼠标 API**：外部程序拿不到鼠标移动/点击/拖拽事件，只能响应键盘。需要鼠标交互的应用（扫雷、纸牌、拖拽排序等）暂不可用，待 SDK 增加鼠标消息接口。
2. **8.3 短名**：磁盘文件目录项仅支持 8.3 短文件名，不支持长文件名与 Unicode 文件名。
3. **无进程隔离**：程序在用户态任务内运行；单个程序越界/崩溃可能波及内核，触发蓝屏保护（#37 待做）。当前不保证模块级容错。
4. **PE32 外部程序加载受限**：内核 `pe.c` 提供 PE32 加载样例，但外部 `.exe` 的完整加载、导入表解析、运行时库支持尚不完整；可靠外部程序仍以 flat `.exe`（HariBin 格式）为准。
5. **窗口能力有限**：仅有矩形填充、画线、单点、文本；无控件、无菜单、无动画合成接口。
6. **网络 API 不对外暴露**：外部程序不能经 `apilib` 直接发起 TCP/SMB/HTTP 连接；网络访问走控制台命令或内核内任务。

## 7. 后续扩展方向（对应清单编号）

- #37 进程/模块隔离：GDI、桌面、打印等独立成进程，模块崩溃不拖垮系统。
- #35 本规范：随 API 增加持续补全，补充控件接口与网络对外接口；鼠标状态读取（28–30）已就位，点击/拖拽事件投递尚未接入外部程序 FIFO。
- #42 内核/程序文件名规整：LFN 长目录项已落地（读/写/删/判重），可支撑 >8 字符文件名；动态链接库与驱动后缀的装载仍待补齐。
