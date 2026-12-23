# MyOS 工程交接清单（索引 · 2026-12-23 拆分）

> 本文件只做导航，不放正文。内容已按「共用 / 32 位线 / 64 位线」拆成三份分册，避免单文件 1800 行、两条线互相撑大上下文。
> 原全量文件完整备份：`MyOS-交接清单-全量备份-20261223.md`（1785 行，字节级保留）。

## 一、文件导航

| 文件 | 谁读 | 内容 | 规模 |
|---|---|---|---|
| `MyOS-共用约束.md` | 两条线都读 | 硬指标（真机可跑 / 工具链可换 / 三层优先级 / 32-64 对等 / 多核 SMT 大小核 / **⑥ 光驱支持** / **⑦ 文件名与 Windows 同名** / **⑧ 盘符可变更**）+ **⑥ 落位现状**、⑦⑧ 现状差距表、32-64 分工边界、需求全量台账（附录 A，含 #76~#80 细则）、工程硬约束（附录 B）、代码量口径（附录 G） | 324 行 |
| `MyOS-32位主线.md` | 32 位窗口 | 1.65~1.79 版本记录、**⑦⑧ 登记与改名/盘符待办**、架构基线（DWM 合成）、已完成/未完成（P0~P3）、拖动 42 帧卡点、已知缺陷、踩坑与禁区、测试手册、关键文件索引、版本演进、下一步、任务管理器/常规应用/字库规划（附录 D/E/F）、uilib 组件矩阵（附录 H） | 1,082 行 |
| `MyOS-64位线.md` | 64 位窗口 | 排期表（M3/M4a/M4b/**N1/N2/D1/D2/M5**）+ 光驱与命名/盘符需求落位、1.66~1.81 版本记录（M0 地址空间 → M1 图形底座 → M2 输入层 → M3 窗口管理 → M4a 桌面壳层 → M4b 用户态窗口 → 1.80 内核产物改名 → **1.81 D1 光驱 ATAPI/ISO9660**）、64 位内核与内核瘦身（附录 C） | 625 行 |
| `MyOS-代码量统计.md` | 两条线共用 | 32 位 + 64 位 + 工具脚本的逐文件行数与逐轮增量（**不拆分**：需要横向对比），含 1.80 补记（改名 + `NOTEPAD.EXE`）与 1.81 增量（cdrom/iso/cdtest） | 294 行 |

> 规模列已改为**含空行的真实行数**（LF 计数）；此前用 `Measure-Object -Line` 统计，四个数都偏低约 22%~28%。

## 二、当前版本

| 线 | 版本 | 交付物 | 一句话状态 |
|---|---|---|---|
| 32 位主线 | **Alpha 1.79** | `SystemKernel.exe` 570,988B / 1,116 sectors、`dwm.exe`、`myos.img` 201,326,592B（SHA256 `F01E3C5A…`）、`myos.vhd`、`myos-install.iso` | 光驱验收六条闭环：E: 盘符 / Joliet 中文长名 / 光盘 exe 双击运行 / 无盘提示 / 弹出 / 换盘自动重挂，另加光盘→C: 跨卷复制；**本轮按硬限制 ⑦ 把记事本盘上名改成 `NOTEPAD.EXE`**（镜像 FAT 目录项已验字节、启动回归到 `DWM: compositor online`、无 `EXC`） |
| 64 位线 | **Alpha 1.81** | `myos64.img` 1,049,088B（SHA256 `DE0446D1…23279`）、`SystemKernel.exe` 430,080B | **D1 光驱（IDE 通道）**：新增 `kernel/cdrom.c`（434 行，ATAPI PACKET PIO：IDENTIFY PACKET DEVICE 判据 / READ CAPACITY / READ(10) / REQUEST SENSE / 弹出装载 / 介质代次）与 `kernel/iso.c`（435 行，ISO9660 PVD + Joliet SVD、路径解析、列目录、按路径读）；文件管理器新增 `CD:` 条目，进去是 `E:\` 真实光盘目录（列目录带字节数 / 进子目录 / 退格回上层 / 文本读进记事本 / `HELLO.EXE` 明确拒绝）；空托盘报 `asc=0x3a` 不卡死；`tools\cdtest.ps1` 四步键鼠端到端 + `smoke64.ps1` 五配置全绿；下一步 D2（AHCI + 块设备层 + U 盘 MSC + 盘符表） |

## 三、两条线的下一步

**⑦⑧ 新硬限制（2026-12-23 登记，两线都要，插在第 ② 层内）**
- ⑦ 命名统一：32 位已完成 5 项（`SystemKernel.exe` 进程名 / `dwm.exe` / `cmd.exe`+标题「命令提示符」/ `calc.exe` / **`NOTEPAD.EXE` 盘上名，本轮改**），剩两项是"从内核拆成独立进程"的活：`taskmgr.exe`（现 `tm2.c` 核内窗口）、`explorer.exe`（桌面 `bootpack.c` + 文件管理器 `ui.c`）；`control.exe`/`regedit.exe`/`devmgmt.msc` 随各自功能落地时直接按表命名。另有一条隐藏前置：`mkdisk.py` 只写 8.3、卷上没有 LFN，`SystemKernel.exe` 现在显示成 `SYSTEMK~1.EXE`，要等 FAT32 LFN 才达标。
- ⑦ 命名统一（64 位）：内核已改名 `SystemKernel.exe`；`dwm.exe`/`cmd.exe`/`taskmgr.exe`/`explorer.exe` 全部还没成独立映像，且**更前置的是 64 位还没有盘上文件系统**——`c:\system\` 卷出来之前，"文件名叫什么"无处落地。所以 64 位的 ⑦ 与「文件系统 + `c:\system\`」同批，排在 M5 之后。
- ⑧ 盘符可变更：32 位要先有「卷表」（现在 `C:` 写死、光驱 `E:` 硬编码），再挂图形/命令两个入口与 `c:\system\config\drives.ini` 持久化；64 位随 D2 块设备/卷管理一起做。两线共用同一份 `drives.ini` 格式与卷标识规则（分区 GUID 优先，退化到卷序列号）。

**32 位（优先级 ② 普通大项）**
- 1.79 已闭环：Joliet 中文长文件名、光驱盘符、光盘 exe 双击运行、未放盘提示、换盘介质代次、光盘→C: 跨卷复制。
- 待做：SATA/AHCI 上的 ATAPI 枚举、U 盘 MSC 与光驱共用块设备接口（抽 `blkdev` 层）、FAT32 LFN、El Torito 自识别、多张不同盘连续换盘。
- 遗留：48 核偶发 `GPF task=dwm`（同配置重跑正常，未定位）、任务管理器打开数秒 QEMU 退出。

**64 位（按 ①→② 顺序）**
- **D1 已交付（1.81，IDE 通道）**：`cdrom.c` + `iso.c` 打通 ATAPI PACKET（PIO 轮询）与 ISO9660/Joliet 只读挂载，`E:` 进文件管理器（列目录 / 进子目录 / 文本进记事本 / 空托盘 `asc=0x3a` 不卡死）；实测 `blocks=98344 joliet=1 root entries=4`，141 字节文本读完 141 字节。**缺口**：AHCI/SATA 通道、PE32 从光盘运行（要 M5 的 PE 加载器 + 32 位兼容层）、Joliet 中文名显示（缺 GBK 字库）、El Torito 自识别、换盘端到端脚本。
- **下一步 D2**：块设备抽象统一（光驱 + AHCI 端口 + U 盘 USB MSC 共用 `read/blocks/gen`），可移除介质代次失效，盘符表（⑧ 的 N2 建在这层之上）；之后 M5 稳定性收尾（堆只读 text + PE 加载器）。
- **M4b/D1 可直接接手的地基**：`wm.c` 的 `wm_uw_*` 五件套、`files_*` 的 `fs_n/fs_name/fs_isdir/fs_bytes/fs_title` 访问层（CD 与内核卷共用同一套渲染）、`cdrom.c` 的 `cd_read/cd_gen/cd_media_check`、`iso.c` 的 `iso_list/iso_read/iso_sync`；`tools\cdtest.ps1` 是可抄的"窗口内导航"脚本模板。
- D1 关键结论（来自 32 位实测，别再踩）：判光驱**不能**靠 `LBA1=0x14/LBA2=0xEB` 签名（QEMU 未发命令前读回全 0，会把 CD 判成 ATA），必须用 `IDENTIFY PACKET DEVICE(0xA1)` 是否返回 DRQ 数据；`iso_read` 必须读进内部 2048B scratch 再按需拷给调用方，否则短缓冲会打烂栈；`mkiso.py` 目录记录里总长与名字长度字段偏移要对（32 字节处写名字长度、`total=33+len` 补齐偶数），否则只列得出父目录项。**1.81 在 64 位复现了前两条结论：`nz=53 pc=40` 才认盘、`iso_rd` 单块中转。**

## 四、改动日志

- **2026-12-23**：64 位 Alpha 1.81 交付（**D1 光驱，IDE 通道**）：新增 `kernel/cdrom.c` 434 行 + `kernel/cdrom.h` 39 行（ATAPI PACKET PIO 全命令族、`IDENTIFY PACKET DEVICE` 判据、介质代次、弹出/装载、REQUEST SENSE）、`kernel/iso.c` 435 行（ISO9660 PVD + Joliet SVD、路径解析、`iso_list`/`iso_read`/`iso_sync` 换盘重挂）、`tools/cdtest.ps1` 118 行（开窗导航四步 + 序列断言）；`wm.c` 文件管理器加 `CD:` 条目与 `fs_n/fs_name/fs_isdir/fs_bytes/fs_title` 访问层（内核卷与光盘共用同一套渲染），新增 `files_sync_title()` 让标题与任务栏跟路径走；`kmain.c` 版本串 1.81 + 启动块（`CD : PASS blocks=98344 entries=4 joliet=1`）；修「光盘子目录退格跳回 C: 而不是回 E:\」一个真 bug。实测：ATAPI 在 `0x170` 通道枚举成功、`MYOS_2026` 卷 Joliet 挂载、根 4 项、141B 文本整段进记事本、`HELLO.EXE` 明确拒绝（PE32 加载器 M5）、空托盘 `asc=0x3a` 不卡死、`smoke64.ps1` 五配置全绿。镜像 1,049,088B / SHA256 `DE0446D1…23279`，`SystemKernel.exe` 430,080B 入口 VA `0x28cf0`。

- **2026-12-23**：登记两条新硬限制 ⑦⑧（正文见 `MyOS-共用约束.md` 第 33~52 行，现状差距表在其后）：**⑦ 系统组件与内置应用文件名一律与 Windows 同名**（`SystemKernel.exe`/`explorer.exe`/`dwm.exe`/`taskmgr.exe`/`cmd.exe`+标题「命令提示符」/`notepad.exe`/`calc.exe`/`control.exe`/`regedit.exe`/`devmgmt.msc`，只同名、实现自研，六处一致、不许一名两用、样例程序豁免），**⑧ 盘符除系统盘外用户可自行变更**（图形+命令双入口、立即生效、冲突拒绝、按卷标识持久化到 `c:\system\config\drives.ini`、可移除介质恢复原盘符）。
- **2026-12-23**：两刀落地验证。① 64 位：构建产物 `obj\kernel.bin` → `obj\SystemKernel.exe`（PE）+ `obj\SystemKernel.flat`（引导扁平副本）+ `SystemKernel.map`，`build.ps1` 打印改 `SystemKernel.exe : 401408 bytes`，重编 `OK`、入口 VA `0x26930` 未变、`smoke64.ps1` 五配置（smp1/2/4/8/4-m128）全绿、镜像字节不变。② 32 位：`tools\mkdisk.py` 的 `DIR_FILES` 把 `NOTE.EXE` 改名 `NOTEPAD.EXE`（合法 8.3，不并存旧名），`mkdisk.py --vhd` 重生成后扫 FAT 目录项验证 `NOTEPAD EXE` 命中、`NOTE EXE` 消失，`smoke.ps1` 启动回归 4 核上线 + 光盘 `MYOS_2026` 挂载 + `DWM: compositor online` + 无 `EXC`；镜像 201,326,592B / SHA256 `F01E3C5A…` 归集到 OSBuild。③ 三份 MD 同步：共用约束加 ⑦⑧ 与现状差距表（32 位 ⑦ 已合规 5 项、⑧ 0 起步；64 位 ⑦ 仅内核名、其余等文件系统，⑧ 等 D2），代码量统计加「1.80 补记」表（64 位 14,846 行 / 工具脚本 4,462 行 / 合计 74,782）。

- **2026-12-23**：64 位 Alpha 1.80 交付（M4b 用户态窗口：`SYS_WM_OPEN/BLIT/POLL/CLOSE/INFO` + `SYS_ALLOC` 六个 syscall，`user\p9_uwin.asm` 一条真 ring-3 GUI 程序，文件管理器 `PAINT.EXE` 真加载；修「用户镜像整页只读导致 ring-3 写自己的全局变量立刻 #PF」「焦点窗口关闭后 `focus_id` 悬空、键盘全哑」「`win_new` 只从头追加槽位，开关几轮后新窗口建不出来」「用户窗口开出来不置顶/任务栏不出按钮」四个真 bug；新增 `tools\uwintest.ps1` 五步键鼠端到端，`smoke64.ps1` 加 `Uwm : PASS` 门槛）。

- **2026-12-23**：32 位 Alpha 1.79 交付（光驱验收六条闭环 + 光盘 exe 双击运行 + 光盘→C: 跨卷复制；修「换盘后 sense 从不发出、UA 永不清除」「旧窗口关闭双释放打烂内存表、新窗口不可见」两个真 bug；清临时调试串、版本号统一 1.79；`SystemKernel.exe` 564,476B）。
- **2026-12-23**：64 位 Alpha 1.79 交付（M4a 桌面壳层：`wm.c` 长到 3,202 行、渐变壁纸 + 4 图标 + 任务栏 + RTC 时钟 + 开始菜单 7 项 + 记事本 + 文件管理器 + `wm_key` 键盘路由；修「PS/2 键盘中断只读 1 字节丢键」「控制台锁抢锁叠行」两个真 bug；新增 `shelltest.ps1`）。代码量口径修正为 LF 计数（64 位 70 文件 / 13,728 行，旧 10,634 作废）。
- **2026-12-23**：清单拆分（本文件改为索引，正文进三份分册，原全量备份保留）。
- **2026-12-23**：64 位 Alpha 1.78 交付（M3 窗口管理：`wm.c`+`wm.h` 1,509 行、dirty-rect 合成、控制台搬进窗口；修「PS/2 Y 轴反向」「阴影带溢出 damage 留黑缝」两个真 bug；新增 `wmtest.ps1`/`smoke64.ps1`）。
- **2026-12-23**：新增硬需求 ⑥ 光驱支持（32/64 都要），登记验收六条口径，排入 D1/D2。
- **2026-12-23**：64 位 Alpha 1.77 交付（M2 收尾，修「回车像死键」「行编辑器画到第 0 行」两个真 bug）。
- **2026-12-23**：64 位 Alpha 1.76 交付（M2 输入层：PS/2 + IOAPIC + 指针，修输入泵饥饿导致 `Proc PENDING`）。
- **2026-12-23**：32 位 Alpha 1.78 交付（多核任意核数 + 光驱 ATAPI/ISO9660 + 光盘浏览窗口）。

## 五、开局必读（新窗口照这个走）

1. 先读 `MyOS-共用约束.md` 的硬指标 ①~⑧ 与三层优先级：**稳定性第一**，地基 → 普通 → 遗留，不得颠倒。⑦（文件名与 Windows 同名）和 ⑧（盘符可变更）属于第 ② 层，新增组件默认就按 ⑦ 的表取名，不要再造自造名。
2. 按任务选线读分册：32 位读 `MyOS-32位主线.md`，64 位读 `MyOS-64位线.md`。
3. 构建与验证（64 位）：`cd E:\OSDev\myos64 ; powershell -ExecutionPolicy Bypass -File .\build.ps1`（末行 `OK`）→ 壳层端到端用 `tools\shelltest.ps1`（桌面/开始菜单/记事本输入/文件管理器/打开文本 7 步）、**用户态窗口用 `tools\uwintest.ps1`（开窗/点两下出标记/关闭按钮/文件管理器启动 PAINT.EXE 5 步）**、**光驱用 `tools\cdtest.ps1`（`-cdrom myos-install.iso`，进 CD: / 进子目录 / 文本进记事本 / 拒绝 PE32 四步，串口断言 `CD : PASS` + `ISO : mounted`；加 `-EmptyTray` 验空托盘 `asc=0x3a`）**、窗口交互用 `tools\wmtest.ps1`（10 步键鼠 + 逐步截图）、命令行回归用 `tools\edittest.ps1`、多配置冒烟用 `tools\smoke64.ps1` → 判据看 `Shell PASS` / `WM PASS` / **`Uwm PASS`** / `Timer PASS` / `Preempt PASS|skipped` / `Proc PASS` / 无 `EXC v=`。注入键鼠记得 PS/2 是相对位移且 Y 轴反向，脚本要自跟踪指针分步移动；端口用 4740+ 之后的新号段（uwintest 4740、cdtest 4741），别撞上轮占用。
4. 构建与验证（32 位）：`cd E:\OSDev\myos\haribote` → `..\..\z_tools\make.exe -r` → `run.bat`（`-smp 4`）→ 判据看 `LOGON OK` / `login True` / `DB:END` / 水印版本号 / 串口无 `EXC`。
5. 交付口径：每轮必须产出**可启动镜像**；汇报用表格按「已完成 / 部分完成 / 未完成」分组；同步刷新 `MyOS-代码量统计.md` 与所属线分册；不擅自调整优先级，不做一项报一项。

