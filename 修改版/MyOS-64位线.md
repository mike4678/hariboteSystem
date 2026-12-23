# MyOS 64 位线（myos64 · Alpha 1.81 当前）

> **开局必读（64 位窗口，30 行内）**：① 构建 `cd E:\OSDev\myos64 ; powershell -ExecutionPolicy Bypass -File .\build.ps1`，末行必须是 `OK`；② 验证分五层：壳层端到端用 `tools\shelltest.ps1`（7 步键鼠：桌面→开始菜单→记事本输入→文件管理器→打开文本）、**用户态窗口用 `tools\uwintest.ps1`（5 步：开窗 → 点两下出标记 → 关闭按钮 → 文件管理器进 APPS → 回车跑 `PAINT.EXE`）**、窗口交互用 `tools\wmtest.ps1`（10 步键鼠 + 逐步截图）、命令行回归用 `tools\edittest.ps1`、多配置冒烟用 `tools\smoke64.ps1`（5 组配置各 22s）；③ 判据：`Shell : PASS menu=1 apps=3 icons=1 keys=7 chars=4 open=no`、`WM : PASS windows=3 …`、**`Uwm : PASS open=1 blits=2 polls=… events=1 body=378x273 tid=…`**、`Timer : PASS (N/N cores ticked)`、`Preempt : PASS|skipped`、`Proc : PASS syscall=… exit0=7 …`、串口零 `EXC v=`；④ 交付：镜像拷到 `E:\OSDev\OSBuild\myos64.img` 并记 SHA256，刷新本文件与 `MyOS-代码量统计.md`；⑤ 下一步是 **D1 光驱线**（可直接照搬 32 位 `atapi.c`/`iso.c` 的结论，见索引第三节），之后 D2 块设备统一、M5 稳定收尾。**键鼠注意**：PS/2 只有相对位移，且设备 Y 轴与屏幕反向，注入脚本必须自己跟踪指针位置分步移动（≤100px/步）。


> 源码 `E:\OSDev\myos64`，交付 `E:\OSDev\OSBuild`。本文件只放 64 位线的版本记录与排期；共用硬限制、需求台账、代码量口径见 `MyOS-共用约束.md`。

### 64 位线排期与「光驱支持」落位（2026-12-23 追加需求）

**已完成的底座**：M0 多核地址空间（1.73）→ M1 图形底座（1.75）→ M2 输入层（1.76 PS/2+IOAPIC，1.77 扩展键/滚轮/行编辑）→ M3 窗口管理（1.78）→ M4a 桌面壳层（1.79）→ **M4b 用户态窗口（1.80）**。

**接下来按第 ① 层 → 第 ② 层顺序推进，新增的光驱需求落位如下**：

| 批次 | 内容 | 层 | 预估 | 状态 |
|---|---|---|---|---|
| M3 | 窗口管理：窗口对象（z 序/焦点/移动/缩放/最小化最大关闭）、dirty-rect 合成、窗口内文本与控制台分区、鼠标点击命中测试 | ① 地基 | 2~3 轮 | **已完成（1.78）** |
| M4a | 桌面壳层：渐变壁纸 / 4 桌面图标 / 正式任务栏 + RTC 时钟 / 开始菜单 7 项 / 记事本 / 文件管理器雏形 / 键盘路由到应用 | ①→② | 1 轮 | **已完成（1.79）** |
| M4b | 用户态图形 syscall（窗口/绘制/输入事件进 ring-3 服务）+ ring-3 应用，文件管理器里的 `.EXE` 可运行 | ① | 1 轮 | **已完成（1.80）** |
| **D1** | **光驱线**：ATA 设备枚举与 `IDENTIFY PACKET DEVICE` → ATAPI `PACKET` 命令族（READ CAPACITY / READ(10) / TEST UNIT READY / 介质在位）→ ISO9660+Joliet 只读挂载 → 盘符接入文件管理器 | ② 普通 | 2 轮 | **已完成 IDE 通道（1.81）**：ATAPI PIO + ISO9660/Joliet + `E:` 进文件管理器；AHCI 通道留 D2 |
| D2 | 块设备抽象统一（光驱 + U 盘 USB MSC + AHCI 共用），可移除介质代次失效，盘符表 | ② 普通 | 1 轮 | 下一步 |
| **N1** | **命名统一（硬限制 ⑦）**：`c:\system\` 卷与文件系统落地后，内核以 `SystemKernel.exe` 进盘、`dwm.exe` 从内核拆成独立合成器进程、`explorer.exe`（桌面+文件管理器）、`taskmgr.exe`、`cmd.exe`（标题「命令提示符」）、`notepad.exe`、`calc.exe` 逐个成独立映像 | ② 普通 | 与 FS 批次同批 | 内核产物名已完成（1.80），其余等文件系统 |
| **N2** | **盘符可变更（硬限制 ⑧）**：卷表 + 卷标识（分区 GUID → 卷序列号）+ 图形/命令双入口 + `c:\system\config\drives.ini` 持久化，系统盘固定 | ② 普通 | 与 D2 同批 | 未开始（前置：FS + 卷层） |
| M5 | 稳定性收尾：堆坏链接写入者定位、退役任务回收、长跑回归 | ③ 遗留 | 1 轮 | 待定 |

**D1 第一步的落地细节（已定，避免下轮再讨论）**：QEMU 侧用 `-cdrom myos-install.iso`（IDE 从通道）与 `-device ide-cd` 验证；读盘统一 2048B/扇区，`READ(10)` 的 LBA 按 2048 计；PIO 路径先跑通（`0x1F0` 主通道 / `0x170` 从通道，`0x0A` PACKET、`0x08` READ），DMA 留到 AHCI 一起做；ISO9660 只做只读挂载（PVD→根目录记录→目录记录链→扩展属性长度跳过），Joliet SVD 优先取 UCS-2 名字。

**命名统一与盘符可变更的落位（2026-12-23 登记，硬限制 ⑦⑧）**

- **上一轮已做（⑦ 第一刀）**：内核构建产物从 `obj\kernel.bin` 改名为 **`obj\SystemKernel.exe`**（真 PE32+，3 段），引导用的扁平副本改名 `obj\SystemKernel.flat`（MBR 按 LBA 加载，所以盘上暂时没有文件名字段），链接 map 改 `obj\SystemKernel.map`，`build.ps1` 第 [3/6]~[6/6] 步与结尾打印同步改。重编结果：`SystemKernel.exe : 401408 bytes`（1.81 起 430,080B）、入口 VA `0x26930`（1.81 起 `0x28cf0`）、镜像 1,049,088B 字节不变，`tools\smoke64.ps1` 五配置（smp1/2/4/8/4-m128）全绿。
- **为什么只改名不做拆分**：64 位现在**没有盘上文件系统**（镜像 = MBR 512B + 2048×512，内核是扁平 payload），`c:\system\` 卷不存在，"文件名叫什么"就只有构建产物这一处能落地。`dwm.exe` / `explorer.exe` / `taskmgr.exe` / `cmd.exe` / `notepad.exe` 要成为独立映像，前置都是「FS + 卷 + PE 加载器（M5 的只读 text 一起做）」，所以排成 N1 与 FS 同批。
- **⑧ 盘符**：64 位目前连"卷"这个概念都没有，先做 D2 的块设备层，再叠卷表与盘符表（N2）；`drives.ini` 格式与卷标识规则与 32 位线共用一份，别各写一套。

### 64 位线 Alpha 1.81 进展与阻塞项（2026-12-23 本轮：D1 光驱 — ATAPI PIO + ISO9660/Joliet + E: 盘符）

**一句话**：64 位第一次有块设备。`kernel/cdrom.c`（新增 434 行）用 PIO 轮询跑通 ATAPI PACKET，`kernel/iso.c`（新增 435 行）把 ISO9660 主卷描述符与 Joliet 补充描述符解析出来，文件管理器多了一个 `CD:` 条目，进去就是 `E:\` 盘符下的真实光盘目录——列目录、进子目录、把 141 字节的中文名文本读进记事本、对着 `HELLO.EXE` 明确拒绝（PE32 加载器还没做）全部实测通过。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `DE0446D1A08F287677E91EEC4EE9FAD263D2986BB1D931C81DA3621FE1323279`）。

| 项 | 状态 | 实测判据（`shots\d1-ui.log` / `shots\d1-boot.log` / `shots\d1-empty.log`） |
|---|---|---|
| ATAPI 枚举 | 已完成 | `CD: ch=0x1f0 drv=0 st=0x50` / `drv=1 st=0x0` / `ch=0x170 drv=0 st=0x50` → `CD: id w0=0x85c0 nz=53 pc=40` → `CD : atapi ch=1 drv=0 blocks=98344`（主通道空、从通道 QEMU DVD-ROM） |
| `IDENTIFY PACKET DEVICE` 判据 | 已完成 | 不信任 `LBA1=0x14/LBA2=0xEB` 签名（QEMU 未发命令前读回全 0），改判 A1 命中 DRQ + 型号串可打印（`nz=53 pc=40`），与 32 位同一条硬结论 |
| PACKET 命令族 | 已完成 | `TEST UNIT READY`、`READ CAPACITY(10)`（98344 块 × 2048B）、`READ(10)` 单块、`REQUEST SENSE`（空盘 `asc=0x3a`）、`PREVENT ALLOW MEDIUM REMOVAL(0)`、`START STOP UNIT` |
| ISO9660 + Joliet | 已完成 | `ISO : mounted blocks=98344 root=27 joliet=1` → `ISO: drive=QEMU DVD-ROM vol=MYOS_2026` → `ISO: root entries=4`（`????.txt 141` / `MYOS.IMG 201326592` / `?? <DIR> 2048` / `HELLO.EXE 1024`）→ `ISO: head of ????.txt = MyOS 2026 Joliet sample...` |
| 盘符接入文件管理器 | 已完成 | `C:\` 根多一项 `CD:`；回车 → 标题与任务栏变 `Files - E:\`，正文 `4 item(s)` 带真实字节数；进子目录 → `Files - E:\??\`；退格回 `E:\`；`iso_list` 每层重挂（`cd_gen` 变了就重解析） |
| 从光盘读文件 | 已完成 | 回车第一个文件 → 记事本标题 `????.txt`、正文即光盘内容（`open E:\????.txt in Notepad (141 of 141 bytes)`） |
| 未放盘 | 已完成 | `-drive if=none,media=cdrom` 空托盘：`CD : atapi ch=1 drv=0 no disc (asc=0x3a)` + `CD : empty drive (insert a disc), asc=0x3a`，启动继续、无卡死、无 `FAILED` |
| 五配置回归 | 已完成 | `smoke64.ps1` smp1/2/4/8/4-m128 全 `OK (Gfx,WM,Shell,Uwm,Timer,Proc,Preempt)`，`Gfx`…`Uwm` 门槛一条没退 |
| PE32 从光盘运行 | ⛔ 明确拒绝 | `'HELLO.EXE' on disc - PE32 loader is M5, not run yet`；64 位的 PE 加载器（含 32 位兼容层 `c:\system\x32\`）尚未存在，这是 ⑥ 第 4 条在 64 位上的**唯一硬缺口** |
| SATA/AHCI 通道 | ⛔ 未做 | 现在只有传统 IDE 通道（`0x1F0/0x170`）。QEMU `-device ich9-ahci` 下的 ATAPI 需 AHCI 端口 + FIS + PRDT，归 D2 |
| Joliet 中文名 | ⚠️ 部分 | 走的是 Joliet 树（名字来自 UCS-2），但 64 位窗口文字网格只有 8×16 ASCII 字形，非 ASCII 一律显示 `?`。要显示中文名得先给 64 位接 GBK 字库（与 32 位 `U2G.TBL` + GB18030.FNT 同源） |
| 换盘 / 弹出 | ⚠️ 有设施未测 | `cd_eject` / `cd_load` / `cd_gen` / `iso_sync` 都在，代码路径齐全，但本轮没有跑"弹出→换盘→重挂"的端到端脚本（32 位已有对应结论可照抄） |
| El Torito 自识别 | ⛔ 未做 | 现在能读安装盘内容（`MYOS.IMG` 就在根目录），但不会判断"自己就是从这张盘启动的" |
| 块设备层 | ⛔ 未做 | `cdrom.c` 是独立驱动，没有 `blkdev` 注册表；D2 要把光驱、U 盘 MSC、AHCI 端口统一到一套 `read/blocks/gen` 接口，盘符表（⑧）也建在那之上 |

**为什么 PIO 轮询而不是中断**：64 位的 IRQ 路由器目前只接管了 IRQ1/IRQ12（PS/2），IRQ14/15 的 IOAPIC 共享路由没做；PIO 轮询在 QEMU 与真机 IDE 上都稳，且与 32 位踩过的"中断里读数据把主循环拖死"完全无关。DMA 与中断版留给 AHCI（D2），那时才需要 PRDT 与完成中断。

**本轮修掉的一个真 bug**：文件管理器从光盘子目录退格时，`cd_path` 里第一层目录没有内嵌 `\`，退格判定走了"回 C: 根"分支，导致 `E:\??\` 按退格直接跳回 `C:\` 而不是回到 `E:\`。改成"有内嵌分隔符就截断；没有且当前非空就回光盘根；已经在光盘根才离开 `E:`"，并在 `shots\d1-ui.log` 里能看到 `cd E:\??\` → `cd E:\` 的正确序列。

**顺手修的一处观感**：`Files` 窗口标题原来在 `win_new` 里写死 `Files - C:\`，进任何目录都不变。新增 `files_sync_title()`，每次重绘按 `fs_title()` 生成 `Files - <盘符><路径>` 并同时刷新标题栏与任务栏按钮（截图里 `Files - E:\`、`Files - E:\??\` 就是这么来的）。



### 64 位线 Alpha 1.80 进展与阻塞项（2026-12-23 上一轮：M4b 用户态窗口 + 内核产物改名）

**一句话**：窗口系统第一次让 **ring-3 程序真正拥有一块画面**。内核保留 chrome（边框 / 标题栏 / 三枚角标 / 拖动 / 焦点 / 任务栏按钮）与事件队列，并把**所有像素拷贝**留在内核；应用侧用 `SYS_ALLOC` 申请像素缓冲、自己画、用 `SYS_WM_BLIT` 交出、用 `SYS_WM_POLL` 收事件。因此 ring-3 既弄不坏帧缓冲，也不会把合成器拖死；任务一死窗口跟着消失。新程序 `user\p9_uwin.asm`（1,324B flat 镜像）就是第一个这样的应用，文件管理器里的 `PAINT.EXE` 回车即启动它。同轮定位并修掉四个真 bug：**用户镜像整页只读导致写自己的全局变量立刻 #PF**、**焦点窗口关闭后 `focus_id` 悬空键盘全哑**、**`win_new` 只从头追加槽位导致开关几轮后新窗口建不出来**、**用户窗口开出来不置顶且任务栏不出按钮**。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `2D93F73C88883EA4F9B89C1264339F55B880944A695C4486E25BA7E78536F9E4`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 新 syscall 六个 | 已完成 | `user.h`：`SYS_WM_OPEN 9` / `SYS_WM_BLIT 10` / `SYS_WM_POLL 11` / `SYS_WM_CLOSE 12` / `SYS_WM_INFO 13` / `SYS_ALLOC 14`；`syscall_handler` 六条 case 直连 `wm_uw_*` 与 `sys_alloc` |
| ABI 结构 | 已完成 | `wm.h` 全 u32 便于 asm 取偏移：`struct uwm_open{char title[32]; u32 x,y,w,h,pad;}`(48B)、`uwm_info{w,h,id,focused;}`(16B)、`uwm_event{kind,x,y,code;}`(16B)；`kind` = `MDOWN 1` / `MUP 2` / `KEY 3` / `CLOSE 5` / `FOCUS 6`；`UWM_EVQ 32` 事件环 |
| `SYS_ALLOC` | 已完成 | 上限 8MiB/次；`as_va_alloc` + 逐页 `as_map_alloc(PG_W\|PG_U)` + `as_region_flags`；p9 申请 378×273×4 = 412,776B ≈ 101 页，清零后交应用 |
| 权限分工 | 已完成 | 内核**永不在绘制时解引用用户指针**：`wm_uw_blit` 先 `pg_user_range` 校验，再 `kmemcpy` 进内核缓冲 `w->ubuf`，然后 `wm_damage` + `wm_flush`；应用只影响自己的 body |
| 事件投递 | 已完成 | body 左键 → `UWM_EV_MDOWN`（坐标已换算成 body 系）；键盘 → `UWM_EV_KEY`（不再喂行编辑，`n_keys_app` 计数）；关闭按钮 → 第一次只投 `UWM_EV_CLOSE` 并置 `closing`，第二次才是内核强制 `win_close`（防卡死窗口） |
| 关闭与回收 | 已完成 | `SYS_WM_CLOSE` 由应用自己关窗（串口 `win=7 closed by its app`）；`sched_exit_current` → `user_on_task_exit(tid)` → `wm_uw_owner_exited`：崩溃/退出都遍历收窗并释放 `ubuf` 与标题 |
| 固定尺寸 | 已完成（设计内） | 用户窗口不吃边缘 resize（`grab_begin` 加 `&& !w->uw`），最大化只打印 `zoom ignored`，避免内核与应用的尺寸协商还没做就先打架 |
| 级联摆放 | 已完成 | 同一应用开第二个窗口时按 28px 阶梯下移，避免正好压住第一个（截图里 win=9 落在 win=7 右下） |
| ring-3 应用 `p9_uwin` | 已完成 | `user\p9_uwin.asm`：开窗(380×300) → `SYS_WM_INFO` 取 body → `SYS_ALLOC` → 首帧（底 `0x203040` + 4px 边框 `0xE8F0FF`）→ 循环 poll：左键把坐标记进 `mkx/mky`（≤32）并重画红块 `0xFF3355`(12×12) + 顶部绿带 `0x3FA34D`(宽 = 点击数×16)，`CLOSE` 则关窗 `exit 0`，无事件 `SYS_YIELD` |
| 自检 | 已完成 | `wm_uwm_selftest()` rc 1..10：等首帧 blit → 校验标题含 `Paint` 与 body>100 → 校验 `ubuf[2,2]==BORDER`、`ubuf[h/2,w/2]==BG` → 人工投一次 `MDOWN(60,50)` → 等事件与下一次 blit → 校验 `ubuf[50,60]==MARK` → `wm_set_focus` 生效；探针 `Uwm : PASS open=1 blits=2 polls=522 events=1 body=378x273 tid=17` |
| 文件管理器真加载 `.EXE` | 已完成 | `fs_apps[]` 加 `PAINT.EXE`；`files_enter()` 新增 `name_is()` 分派：`PAINT.EXE` → `user_launch(9)`（串口 `Files : launch 'PAINT.EXE' -> ring-3 tid=19`），`NOTEPAD.EXE`/`FILES.EXE` → 内核侧应用 |
| **用户镜像只读（真 bug）** | 已修 | `load_image` 原本把镜像页 `pg_protect(PG_U\|PG_OWNED)` 去掉写位，flat 镜像没有节表 → p9 第一句 `mov [rel wid],rax` 就 `#PF`（`cr2=0x800001035c`）。改为整页可写并注明「只读 text 等 PE 加载器（M5）」，写位加上后同一镜像一次跑通 |
| **焦点悬空（真 bug）** | 已修 | `win_close` 只把 `focus_id` 置 -1，关掉聚焦窗口后键盘全哑（注入 `Down/Enter` 无任何反应，只能靠再点一次窗口救回来）。改为关闭后把焦点交给当前最高可见窗口并刷双方标题栏 |
| **槽位不回收（真 bug）** | 已修 | `win_new` 只在 `n_win++` 时往后追加，开关几轮后 `n_win` 顶到 `WM_MAX_WIN=8` → 新窗口建不出来（现象：文件管理器图标点了「已打开」但屏幕上没有窗口、任务栏无按钮）。改为先找 `!used` 空槽复用，满 8 个才失败 |
| **开窗不置顶 / 任务栏不刷（真 bug）** | 已修 | `wm_uw_open` 建窗后只 damage 自己，新窗口落在既有窗口后面、任务栏也不出按钮。改为 `wm_raise` + `wm_set_focus`（顺带 damage 任务栏）+ `wm_flush` |
| 内存与容量 | 已完成 | `kernel.bin` 401,408B（+8,192B）、入口 VA 0x26930 不变、镜像 1,049,088B 未涨；像素缓冲走 `SYS_ALLOC` 而非静态数组（大块静态数组会顶爆镜像，与 1.78 `cdrom.c`、1.79 记事本行索引同一条经验） |

**M4b 端到端实测**（`tools\uwintest.ps1`，QEMU monitor 注入键鼠 + 每步截图，端口 4740）：开窗快照 → 点 body(560,300) 与 (700,380) 出两块红标记 + 绿带变宽 → 点关闭角标(834,154) → `close request` → `win=7 closed by its app (tid=17)`，窗口与任务栏按钮一起消失 → 点 Files 图标 → 回车进 `C:\APPS`（列出 `NOTEPAD.EXE`/`FILES.EXE`/`PAINT.EXE`） → Down×2 + Enter → `Files : launch 'PAINT.EXE' -> ring-3 tid=19` + `open win=9 'User Paint'`。截图见 `E:\OSDev\OSBuild\myos64-m4b-1.80-window/-clicks/-closed/-apps/-launch.png`。同时复跑 `tools\shelltest.ps1` 确认 M4 七步未回归（菜单项 → 记事本键入 → Files → README.TXT 打开 → 关窗）。

**冒烟矩阵**（`tools\smoke64.ps1`）：`-smp 1/2/4/8` 与 `-smp 4 -m 128` 五组各 22s 全绿，门槛本轮加 `Uwm : PASS`（现为 `Gfx` / `WM` / `Shell` / `Uwm` / `Timer` / `Proc` / `Preempt`），零 `EXC v=`。各配置 `Uwm` 实测：`smp1 tid=12 polls=3`、`smp2 tid=15 polls=1576`、`smp4 tid=17 polls=424`、`smp8 tid=18 polls=1903`、`smp4-m128 tid=17 polls=596`，`body=378x273` 恒定。

**已知边界**：① 用户窗口固定尺寸，不能缩放/最大化（`zoom ignored`）；② 只投 `MDOWN`/`KEY`/`CLOSE`/`FOCUS`，**没有 `MUP`、拖动、滚轮事件**；③ 空闲靠 `SYS_YIELD` 空转轮询，没有阻塞 sleep（一个空闲窗口常驻占一核，`polls` 计数即证据）；④ flat 镜像无节表 → 整页可写，只读 text 留到 PE 加载器；⑤ 记事本仍不能存盘、控制台无滚动历史、中文字形未入库；⑥ 多核异常路径同核重入持锁时仍可能叠一行日志。

**下一步（D1 光驱线）**：`kernel\atapi.c` + `iso.c` 按 32 位 1.79 的结论重写（判定用 `IDENTIFY PACKET DEVICE(0xA1)` 而非 `LBA1/LBA2` 签名；`iso_read` 必须先读进内部 2048B scratch），然后接 `blkdev` 层给文件管理器加盘符。


### 64 位线 Alpha 1.79 进展与阻塞项（2026-12-23 上一轮：M4a 桌面壳层）

**一句话**：窗口系统之上补齐了**桌面壳层**——渐变壁纸 + 4 个矢量桌面图标、正式任务栏（Start orb + 窗口按钮 + RTC 双行时钟）、7 项开始菜单、带行缓冲的记事本（标题实时显示行列读数）、只读内置卷的文件管理器（`.TXT` 回车直接送进记事本）、键盘事件先路由给应用再落行编辑。同轮定位并修掉两个真 bug：**PS/2 键盘中断只读 1 字节导致快速输入丢键**、**控制台锁自旋超时抢锁导致多核日志叠行**。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `D3E475EEF451691754F3DEBBB913FB6602D7F580FCF544197F4CDF0F12906112`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 壁纸 | 已完成 | 竖向渐变整屏一次绘制；逐像素径向光晕评估后放弃（TCG 下每帧全屏太贵） |
| 桌面图标 | 已完成 | 4 个 48×48 矢量图标（My Computer → SysInfo / Command Prompt → 控制台 / Notepad / Files），两行居中标签，首次单击选中、再击打开：壳层自检 `icons=1` |
| 任务栏 | 已完成 | 118px 定宽按钮自 x=110 起排，Start orb + 文字，右侧两行时钟（CMOS RTC + BCD 转换，读失败回退 uptime）；每秒只 damage 100×40 区域 |
| 开始菜单 | 已完成 | `SM_W=300`/`SM_ITEM=38`/`SM_HDR=38`，7 项（Command Prompt / Notepad / Files / System Info / Aero demo / About MyOS / Shut down…），`paint_overlay()` 在场景合成最后统一覆盖所有窗口；Aero 与 About 之间画分隔线（画在 `r.y+r.h-2` 避免压字）；About 用 `i`、Shut down 用 `P` 作角标避开 Aero 的 `A`：`menu=1` |
| 输入分发 | 已完成 | `grab_begin()` 顺序 = 开始菜单 → 任务栏 → `wm_hit` → 桌面 → 空白取消焦点；`wm_key()` 在 `input_thread` 里 Alt+Tab 之后、`le_feed` 之前调用，被应用消费则不再喂行编辑；只接受按下事件；Esc 关菜单 |
| 记事本 | 已完成 | 512×200 行缓冲（首次打开 `kmalloc` ≈100KB）+ 行长表；Enter 拆行 / BS 合并 / Del / 方向 / Home / End / Tab 两空格；damage 粒度分三档（普通输入只刷旧新 caret 行、结构编辑从 `note_dirty_from` 刷到底、滚动整块 body）；打开时 caret 置文末便于追加；标题显示 `文件名  (行:列)`，字符串变化才刷标题栏 + 整条任务栏；Ctrl+S 明确提示「M4 卷只读」 |
| 文件管理器 | 已完成 | 内置只读卷 `APPS<DIR>` / `README.TXT` / `SYSTEM.INI` / `HELLO.TXT` + `APPS` 子目录；↑↓ / Home / End / Enter / Backspace / Esc；Enter 打开 `.TXT` → 启动记事本 + `note_load` + 设标题；`.EXE` 打印 `cannot run yet (M4b: ring-3 apps)`；每次打开都重置到根目录首项（确定性 + 从头浏览） |
| 壳层自检 | 已完成 | `wm_shell_selftest()` 7 步（rc 2..13），探针 `wm_shell_probe()`：`Shell : PASS menu=1 apps=3 icons=1 keys=7 chars=4 open=no` |
| **PS/2 丢字节（真 bug）** | 已修 | `ps2_irq_kbd()` 原本每次中断只读 1 字节，QEMU 边沿触发 IOAPIC 下第二个扫描码不产生新边沿 → 快速注入时每隔一键丢一键（实测 "hi m4/ok" 丢 `k` 与回车）。改为循环排空输出缓冲（≤32 字节，逐字节按 `ST_AUX_DATA` 分派键/鼠），修后 9 键全到、标题读数为 `(21:1)` |
| **控制台锁自死锁（真 bug）** | 已修（有边界） | `con_lock` 自旋超 2,000 万次会抢锁续写 → 多核并发输出叠行（`Desktop :` 压在 `Shell : PASS` 上）。把阈值提到 1e8/1e9 试验：**1e9 直接让启动挂死**，证明存在同核 IRQ 重入路径，抢锁是保命阀。最终加 `cpu_irq_save/restore`（pushfq/popfq + cli），`kprintf`/`kputs` 持锁期间屏蔽中断，`kputs` 拆 `kputs_u`（无锁）+ 加锁版；`user fault` 那处叠行消失 |
| 内存与容量 | 已完成 | `kernel.bin` 393,216B、入口 VA 0x26930、镜像 1,049,088B 未涨；记事本行索引块走 `kmalloc` 而非静态数组（静态化会顶爆镜像上限，与 1.78 `cdrom.c` 同一条经验） |

**M4a 端到端实测**（`tools\shelltest.ps1`，QEMU monitor 注入键鼠 + 每步截图）：桌面快照 → 点 Start(50,1002) → 点 Notepad 项(150,768) → 键入 `h i 空格 m 4 回车 o k 回车` → 双击 Files 图标(60,320) → Down+Enter 打开文本 → 关 Notepad(1006,133)。七步全部按预期落库，截图见 `E:\OSDev\OSBuild\myos64-m4-1.79-desktop/-startmenu/-notepad/-files/-open-txt.png`。

**冒烟矩阵**（`tools\smoke64.ps1`）：`-smp 1/2/4/8` 与 `-smp 4 -m 128` 五组各 22s 全绿，门槛本轮加了 `Shell : PASS`（`Gfx` / `WM` / `Shell` / `Timer` / `Proc` / `Preempt`），零 `EXC v=`。

**已知边界**：① 控制台无滚动历史，滚轮仍只累加计数；② 记事本不能保存（M4 卷只读），Ctrl+S 只有提示；③ 窗口仍整块重画（拖一个 760×660 窗 ≈50 万像素，TCG 下偏重）；④ 文件管理器里的 `.EXE` 不能运行——要等 M4b 的用户态图形 syscall 与 ring-3 应用；⑤ 多核并发 `kprintf` 在「异常路径同核重入已持锁」时仍可能叠行（`Shell : PASS` / `Desktop :` 那一处），已作为已知边界记录在 `asm64.asm` 注释里；⑥ 中文字形仍未入库，壳层全部 ASCII。

**下一步（M4b）**：用户态图形 syscall（窗口创建/绘制/输入事件投递给 ring-3 服务）+ 一条 `user\p9_*.asm` 级别的 ring-3 应用，把文件管理器的 `.EXE` 分支接到真加载；已经有 `user.c` 的 `SYS_*` 与 `sched_create_user_task` 可直接扩。


### 64 位线 Alpha 1.78 进展与阻塞项（2026-12-23 上一轮：M3 窗口管理）

**一句话**：图形层从“整屏重绘 + 一个文本层”升级为**窗口系统**：窗口对象（z 序 / 焦点 / 标题栏三枚角标按钮 / 拖动 / 三向缩放 / 最大化 / 最小化 / 关闭）、dirty-rect 合成器（只重合成受损矩形）、每窗口独立文本网格（控制台搬进窗口，`kprintf` 与行编辑零改动照旧工作）、鼠标命中测试（角标 / 标题栏 / 边缘 / 任务条）。同轮修掉两个真 bug：**PS/2 的 Y 轴方向按反**（设备 `dy>0` 是“向上”）、**窗口阴影带比 damage 矩形宽 9px** 导致拖过之处留黑竖缝。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `A6DE57259994941737AA53870D1EB668060C27404D36D99D92649E831CE41CFC`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 窗口对象 | 已完成 | 新增 `kernel\wm.c`（1,472 行）+ `wm.h`（37 行）：`struct wm_win`（矩形 / z / id / flags / 标题 / 文本网格 / 自绘回调 / 还原矩形 / 可否关闭），上限 8 窗口，`win_new`/`win_drop` 走 `kmalloc`/`kfree` |
| z 序与焦点 | 已完成 | 单调 `z_seq`，合成时对可见窗口按 z 插入排序逐层画；点击即 `wm_raise` + `wm_set_focus`；标题栏分「激活 / 非激活」两套渐变。串口 `WM click : win=2 'System' at 1000,55` → `WM click : win=1 'Command Prompt' at 300,55` 反向切换，截图 Z 序正确 |
| 标题栏角标 | 已完成 | 最小化 / 最大化 / 关闭三枚 18×16 圆角按钮 + 矢量字形；关闭控制台被拒（`WM close : refused, 'Command Prompt' is a kernel service`），其余窗口正常销毁并从任务条消失 |
| 拖动 | 已完成 | 标题栏按下取抓取偏移；移动时先 damage 旧矩形→改几何→damage 新矩形，钳位屏幕内且标题栏不出底：`WM drag : win=2 'System' -> 440,285` |
| 缩放 | 已完成 | 右边 / 下边 / 右下角 7px 命中带，最小 220×140；拖拽中不改网格形状（绘制按 body 裁剪），松手才 relayout：`WM resize : begin win=3 'Aero' 456x328` → `WM resize : win=3 'Aero' -> 256x178 grid=30x8` |
| 最大化 / 还原 | 已完成 | 保存还原矩形，铺到 `(2,2,fb.w-4,fb.h-46)`：`WM button : zoom win=1 'Command Prompt' -> maximized` / `-> restored`；最大化后网格 157×58，内容按下端对齐保留（回滚不丢） |
| 最小化 / 还原 | 已完成 | 最小化时把焦点交给当前最高窗口（不再留一片非激活标题栏）；任务条按钮还原并抬升：`WM button : minimize win=2 'System'` → `WM taskstrip : restore win=2 'System'` |
| dirty-rect 合成 | 已完成 | `wm_damage` 维护最多 24 个矩形，相交或相距 2px 即并为包围盒（表满退化为整屏，**绝不丢块**）；`wm_flush` 逐矩形「壁纸→窗口按 z 序」重合成后 `fb_present_rect`，指针先 `cursor_hide` 后 `cursor_redraw`；自检直接比对 LFB 与后备缓冲同一像素 |
| 每窗口文本网格 | 已完成 | 8×16 字模 + 每格 16 色属性，控制台 93×38；单字符只 damage 一格 8×16，仅换行滚动才整块重画：`Console window : text grid + dirty-rect present, line editor attached` |
| 控制台搬进窗口 | 已完成 | `vga_putc/gotoxy/getpos/clear` 在 `wm_console_active()` 时整体转发到 `wm_console_*`，`kprintf`、行编辑、`LE rep y=..` 逻辑零改动；行编辑回归仍出 `aXbc` / `aXbc77` / `ep` |
| 命中测试 | 已完成 | `wm_hit` 取包含该点的最高 z 窗口；自检先把 System 窗压到控制台上方、再反抬控制台，两次 `wm_hit` 都跟随 z 序；点桌面空白 `wm_set_focus(-1)` |
| 任务条 | 已完成（M3 最小版） | 底部 40px 玻璃条，按存活窗口序画 140×28 按钮（聚焦高亮 / 最小化变暗），点击 = 还原 / 最小化 / 聚焦；M4 扩成正式任务栏 + 开始菜单 |
| 自检 | 已完成 | `WM : PASS windows=3 grid=93x38 dmg=11 presents=3 px=2622464`；6 项断言（窗口数、网格尺寸、网格读写、命中、damage→LFB 像素一致、z 序双向），任一失败即 `WM : FAILED rc=N` |
| PS/2 Y 轴方向反了（真 bug） | 已修 | 设备 `dy>0` 表示“向上”，原码直接 `cy += dy`，指针与拖动整体反向。用监视器 `mouse_move -3000 -3000` 抓出设备包 `dx=-127,dy=+127` 才定位；改为入口处取反一次（`cursor_move_by(dx, -dy)`），修后脚本按屏幕坐标点击一次到位 |
| 阴影带溢出 damage（真 bug） | 已修 | 阴影只画右 6px / 下 8px 两条带，首版带宽取了 `SHADOW_DX+RADIUS`，比 damage 矩形宽 9px → 拖动路径上每步留一条 7px 黑竖缝（截图为证）；改为严格贴合阴影矩形边缘后缝隙消失 |
| 内存与 relayout | 已完成 | 控制台网格 93×38×2B≈7KB，每窗口独立 `kmalloc`；切尺寸时按下端对齐搬运旧内容再释放旧块，最大化 / 还原不丢回滚行 |

**M3 交互端到端实测**（`tools\wmtest.ps1`，QEMU monitor 注入键鼠 + 逐步截图）：点 System 标题栏（聚焦 + 抬升）→ 拖到 440,285 压住控制台 → 点控制台标题栏夺回前景 → 拖 Aero 右下角缩到 256×178 → 点 Aero 关闭 → 点 System 最小化 → 任务条还原 → 控制台最大化 / 还原 → `alt-tab` 换焦点。八步全部按预期落库，串口九条 `WM` 记录与逐张截图一一对应。

**冒烟矩阵**（`tools\smoke64.ps1`）：`-smp 1/2/4/8` 与 `-smp 4 -m 128` 五组各 22s，全绿（`Gfx PASS` / `WM PASS` / `Timer PASS` / `Preempt PASS|skipped` / `Proc PASS`，零 `EXC v=`）；1/2 核 `Preempt : skipped (needs 3+ APs)` 属设计内降级判据。

**已知边界**：① 窗口只能整块重画，拖一个 760×660 窗口每帧约 50 万像素，TCG 下跟手但明显偏重（静止场景已被脏矩形压到一格 / 几行）；② 中文字形尚未入库，窗口标题与内容只能 ASCII；③ 网格属性只存 16 色索引，无粗体 / 斜体 / 字缩放；④ 无 per-window backing store，被遮挡部分每次重画；⑤ 滚轮仍只累加计数，控制台滚动容器待 M4；⑥ 任务条是最小版，开始菜单 / 桌面图标 / 壁纸设置在 M4。

### 64 位线 Alpha 1.77 进展与阻塞项（2026-12-23 本轮：M2 收尾—扩展键 / 滚轮 / 控制台行编辑）

**一句话**：输入层从“能打字、能移动指针”补成“能编辑”。键盘补齐 `0xE0` 扩展键（方向键 / Home / End / PgUp / PgDn / Ins / Del / 右 Ctrl / 右 Alt / 小键盘 `/`）与 F1–F12，鼠标走 IntelliMouse 握手拿到滚轮与 4 字节包、按钮给出按下/抬起语义，控制台上线带历史与光标移动的行编辑器。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `7F80F6A0278C4E92BD85B821D4EC8F50BD99D2597C8F1B555FA29E8C5E59F9A5`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| `0xE0` 扩展键解码 | 已完成 | 扫到 `0xE0` 置前缀，下一字节走 `ext_code()`：`0x4B/0x4D/0x48/0x50`→Left/Right/Up/Down，`0x47/0x4F/0x49/0x51`→Home/End/PgUp/PgDn，`0x52/0x53`→Ins/Del，`0x1D/0x38`→右 Ctrl/右 Alt（同步改 mods 状态），`0x1C/0x35`→小键盘 Enter/`/`；`0xE1`（Pause）吞掉后 2 字节 |
| F1–F12 | 已完成 | `0x3B..0x44` / `0x57` / `0x58` → `KEY_F1..F12` |
| 事件结构升级 | 已完成 | `struct input_event` 增 `code`(KEY_*)、`mods`(Shift/Ctrl/Alt/Caps)；原 `key` 仍保留翻译后的 ASCII |
| Enter/BS/Tab/Esc 归一 | 已完成（真 bug） | 这四个键在扫描码表里是字符（`'\n'`/`'\b'`…），早先只填 `key` 不填 `code`，行编辑器按 `code` 分派 → **回车像死键**：所有后续输入都被追加到同一行。现按字符反填 `KEY_ENTER/BS/TAB/ESC` 后，回车/换行恢复正常 |
| IntelliMouse 握手 | 已完成 | `0xF3 200 / 0xF3 100 / 0xF3 80` + `0xF2` 读 id，id=3/4 则切 4 字节包；启动行 `Line edit : ready (..., wheel=1)` 即为握手成功判据 |
| 滚轮与按钮语义 | 已完成 | 4 字节包第 4 字节取有符号 4 位滚轮增量（`m_dz`）；按钮按包间 XOR 出 `btn_changed` 掩码；实测 `Click : left down at 640,512` / `left up at 840,392`，`Pointer : live at ... wheel=1` |
| 控制台行编辑 | 已完成 | 新增 `lineedit.c`：72 字符行缓冲 + 8 条历史，左/右/Home/End 移光标、Del/BS 删字符、Up/Down 调历史、Tab 按 4 列对齐，整行重绘走 `vga_gotoxy`+`vga_putc` |
| `vga_getpos()` | 已完成 | 新增取当前文本光标（字符格），行编辑器据此决定重绘哪一行 |
| 行编辑器重绘行错位（真 bug） | 已修 | ① `vga_gotoxy(x,y)` 的参数序是 **(列, 行)**，首版按 (行, 列) 传，把行画到了第 0 行并覆盖桌面预览标题（截图为证）；② 缓存起始行在滚屏后失效，改为每次 `vga_getpos()` 现取。修正后调试串口日志稳定为 `LE rep y=63`（始终最后一行） |
| 多核稳定性 | 已达成（本轮口径） | `-smp 4` 45s：`Timer PASS(4/4)`、`Preempt PASS`、`Proc PASS syscalls=123 exit0=7 exitbad=2 badptr=1 fork=2 exec=1 wait=1 demand=1 cow=2 frames=16898`、零 `EXC v=`；`repairs=1` 仍在（启动期、自愈兜住） |

**行编辑端到端实测**（`tools\edittest.ps1`，QEMU monitor 注入）：键入 `abc` → `←` `←` → `shift-x` 插入 → 回车，得 `aXbc`；按 `↑` 召回上一行并追加 `77` → `aXbc77`；再输入 `keep` → Home → Del ×2 → `ep`。屏幕底部三行依次为 `aXbc` / `aXbc77` / `ep`。

**已知边界**：`kprintf` 与行编辑共用同一光标，行编辑期间若有内核日志插入（如首次 `Click` 行），该行会被推上而重绘落在末行，属于“文本层无窗口概念”的过渡期问题，M3 合成器接管后消失；历史只存 8 条、单行 ≤72 字符；无 Ctrl+C/Ctrl+L 等控制键；滚轮只累加计数，尚无滚动容器消费它。

### 64 位线 Alpha 1.76 进展与阻塞项（2026-12-23 本轮：M2 输入层 + IOAPIC 派发）

**一句话**：中断从"8259 直连"升级到 **ACPI MADT → IOAPIC 红表路由**，PS/2 键盘与鼠标真机通路打通，键盘在图形控制台上回显、鼠标指针上屏且只写 LFB 无残影；同轮修掉一个由输入任务引起的**调度饥饿**回归。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `B6B9EB0105AC1EB6FCBAF1470E4E3DE940FFCEC9FDFDD700AA415249C0CBC54F`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| ACPI MADT 中断源覆盖（type 2 / ISO） | 已完成 | `acpi_iso` 表（上限 24 条）+ `acpi_irq_gsi(irq)/acpi_irq_flags(irq)`；IRQ→GSI 不再恒等假设，极性/触发按 flags 解释 |
| IOAPIC 枚举与红表编程 | 已完成 | `IOAPIC : pins programmed`；MMIO IOREGSEL/IOWIN、GSI base 按 0 / 24+24(i-1)、写序「先高 32 位→带 mask 写低半→解 mask」 |
| IRQ1 / IRQ12 派发到本核 | 已完成 | `IRQ : IOAPIC pins programmed, 8259 masked, kbd=IRQ1 vec 0x21, mouse=IRQ12 vec 0x2C`；`isr_handler` 先判 `0x20..0x2F` 走 `irq_dispatch`，EOI 分路径（IOAPIC→`lapic_eoi`，8259→`pic_eoi`） |
| PS/2 8042 初始化 | 已完成 | `PS/2 : controller ok keyboard=1 mouse=1 (8042 cfg bit0/bit1)`；禁双口→自检 0xAA/0x55→测 AUX→配置字节置 bit0/bit1、bit6 翻译、清 bit4 |
| 键盘解码 + 事件队列 | 已完成 | scancode set 1 → ASCII 双表（普通/Shift）+ Caps/Ctrl + `0xE0` 扩展码丢弃；64 项环形队列，满则 `n_dropped++` |
| 鼠标 3 字节包 + 增量累加 | 已完成 | 重同步（`b&0x08`）、溢出钳位、按钮取 `mbuf[0]&7`；`m_lock + spin_irqsave` 累加，锁不在 IRQ 里嵌套 |
| 软件鼠标指针（只写 LFB） | 已完成 | 12×19 箭头位图，擦除靠 `fb_present_rect` 从后缓冲重绘真背景，**不用背景保存区** → 换行/滚屏不留残影；`Pointer : live at 894,372 buttons=0` |
| 控制台与指针共存 | 已完成 | `fb_putc` 改为 hide→画字符→单格 `fb_present_rect(8,16)`→redraw；`fb_newline` 滚屏后整屏 present |
| 键盘回显（端到端） | 已完成 | QEMU `sendkey` 键入 `hello myos 64`，屏上原样出现；`\b` 退格、`\n` 换行生效 |
| 调度饥饿回归（真 bug） | 已修 | 输入泵最初挂 `PRIO_HIGH` 且只 `sched_yield()` 不阻塞 → 与它同核的 PRIO_NORMAL 用户任务拿不到时间片，`Proc` 探针退化为 `PENDING exit0=5 demand=0 ring3ticks=6 usercpus=2`；降到 `PRIO_NORMAL` 后 `Proc PASS exit0=7 demand=1 ring3ticks=27 usercpus=4` |
| 多核稳定性 | 已达成（本轮口径） | `-smp 4` 45s：`Timer PASS (4/4)`、`Preempt PASS`、`Proc PASS syscalls=123 exit0=7 exitbad=2 badptr=1 fork=2 exec=1 wait=1 demand=1 cow=2 frames=16898`，零 `EXC v=`；`repairs=1`（堆自愈兜住，写入者仍未定位） |

**新增文件**：`kernel/ioapic.c`(177)/`.h`(21)、`kernel/ps2.c`(326)/`.h`(30)、`kernel/irq.c`(91)/`.h`(12)；`cursor.c`(118)/`.h`(14) 重写为"只写 LFB + 从后缓冲擦除"；`acpi.c` 增 ISO 解析，`idt.c` 增 IRQ 前置分流，`vga.c` 增单格呈现，`fb.c` 增 `fb_lfb_pixel`。

**M2 未做（下一轮候选）**：扩展键（方向键/右 Ctrl/小键盘 `/`，`0xE0` 前缀仍丢弃）、鼠标加速与滚轮、按钮事件语义（现只有 `m_buttons` 位）、控制台行编辑（历史/光标移动）、中文 8×16 以外的字库。

### 64 位线 Alpha 1.75 进展与阻塞项（2026-12-22 本轮：M1 图形底座 + 两处真 bug 修复）

**一句话**：真彩色 32bpp 图形底座跑通并上屏（VBE 1280×1024×32、软件后备缓冲、alpha 合成、抗锯齿圆角），同时挖出并修掉两个**长期存在**的存储管理缺陷——堆边界标签错乱、退场任务栈被回收后仍被执行。交付镜像 `E:\OSDev\OSBuild\myos64.img`（1,049,088B，SHA256 `BA4F26FD9FA0424C460AF66D6C7CF3DE6591171310E05B3C490663299BCAAD32`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| VBE 模式枚举择优（32bpp，上限 1280×1024） | 已完成 | `Framebuffer : VBE 1280x1024 bpp=32 pitch=5120 lfb=0xfd000000`；枚举 0x4F00/0x4F01/0x4F02 逐个试模式，失败回落 0x105 |
| 软件后备缓冲 + present | 已完成 | `Gfx : PASS 1280x1024x32 pitch=5120 backbuf=5242880 bytes rc=0`；`fb_bb_init` 5MB，`fb_present` 全屏 BLIT 到 LFB |
| alpha 合成 / 垂直渐变 / 抗锯齿圆角 / 玻璃卡片 | 已完成 | 自测三段（逐通道混合对照、圆角角落透明、后备缓冲→LFB→读回）rc=0；截图 `shots/g21.png` |
| 8bpp/32bpp 双路控制台 | 已完成 | 32bpp 用 16 色调色板映射 RGB，`fb_draw_char/fb_scroll_up/fb_clear` 双路；8bpp 回落路径保留 |
| 堆边界标签（prev_size）一致性 | 已完成（真 bug） | 原 `kmalloc` bump 路径写 `prev_size=0`、切分后不更新后继块，导致 `kfree` 反向合并算错前驱→空闲链被写成非规范指针→`free_list_unlink+0x13` #GP（本轮崩溃复现矩阵里的两次崩点） |
| 空闲链合法性校验 + 自愈 | 已完成 | `blk_plausible()` + `free_list_trim()`：遇非法链接即截断并打印 `Heap: free-list cut after a bad link (repairs=N)`，不再让一个坏指针把整机带走 |
| 退场任务不再回收栈/描述符（改退役链） | 已完成（真 bug） | 僵尸任务被 `kfree` 后若仍可从 runq 链接或陈旧 `current[]` 抵达，恢复的帧就跑在已复用内存上（症状：`rip=0x3` #UD、rsp 落在后备缓冲区内）。改为挂每核 `retired` 链（`sched_retired` 计数），以 16KiB/任务 换掉整类崩溃 |
| 多核稳定性 | 已达成（本轮口径） | `-smp 4` 反复 20–40s 跑：`Timer PASS (4/4)`、`Preempt PASS`、`Proc PASS syscalls=123 ... usercpus=4 frames=16898`，零 `EXC v=`；`-smp 1` 亦 PASS |

**崩溃定位方法（可复用）**：`obj\kernel.map` 取 Publics 区 `^\s+[0-9A-Fa-f]{4}:[0-9A-Fa-f]{8}\s+(\S+)\s+([0-9A-Fa-f]{16})`，按地址取 ≤RIP 的最大符号；本轮据此把 `rip=0x27423` 定位到 `free_list_unlink+0x13`。第二步在异常打印里临时加 `RSP/frame`，发现 rsp 落在 5MB 后备缓冲区内——直接把"帧跑在别人的内存上"这条线索坐实。

**本轮新增的墙（下一步）**：
- 退场任务只退役不回收：每退出一个任务泄漏 16KiB（堆 64MB，短跑无感）。要复用必须重写进程回收：等 runq/`current[]` 都不再引用、且栈上无活帧后再 kfree，不能像旧代码那样在切换点直接 free。
- 空闲链仍会偶发出现坏链接（本轮 `repairs=1~3`，出现在启动 400ms 调度密集期），已靠自愈兜住，未定位到写入者；下一步可把 `blk_plausible` 失败时的 owner 地址/字段值打进日志，顺链回溯。
- 图形仅 1280×1024 上限（TCG 可承受），抬高需先做 dirty-rect 局部刷新；`fb_present()` 目前是全屏 5MB 拷贝。
- 中文 16×16 字库、Aero 背景模糊、真机 GOP/VBE 差异仍未做。

### 64 位线 Alpha 1.73 进展与阻塞项（2026-12-22 本轮：M0 per-core 地址空间 + 三把锁）

**起因**：1.72 把核数上限抬到 256 并实测 96 核，但"当前地址空间"仍是全局单个 `g_current_as`，用户任务又全部钉在 cpu0——核再多也只有一核在跑 ring3，等于白扩。本轮把地址空间改成按核记账，并让用户任务按拓扑撒到各核。

**已完成（`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 294,912B，SHA256 `BB558E76454C0854CFAAE6D9453FB63975E4AA64C448DC683781EE0A80944329`，已归集 `E:\OSDev\OSBuild\myos64.img`）**

1. **per-core 当前地址空间**（`paging.c/.h`）：`static struct addrspace *g_as_cur[256]` 取代全局量，下标用 `as_cpu_slot()`（`CPUID.1.EBX[31:24]`，LAPIC 未映射前也能用）；`pg_init()` 把 256 槽全指向内核空间；`as_current()` 空槽回落 `&g_kernel_as`。
2. **`struct addrspace` 加 `refs`**：1 = 拥有它的任务，+1 = 每个正在跑它的核。`as_switch()` 换空间时旧空间 `refs>1` 才减、新空间（非内核）加；`as_destroy()` 改成**释放**语义——`refs>1` 只减一并返回，最后一份引用才拆表，且拆表前若本核正跑它先切回内核空间（否则另一核 CR3 还指着已释放的页表）。
3. **创建与启动拆开**（`sched.c/.h`）：`sched_create_task_on()` 只建不排队，新增 `sched_start_task()` 才置 RUNNABLE + 入队 + 发重调度 IPI；`sched_create_task()` / `sched_create_user_task*()` 的调用方统一在字段填完后 start。原因见下方踩坑一。
4. **用户任务撒核**：`user_spawn()` 用 `SCHED_ANY_CPU`（拓扑感知投放）再 `sched_start_task`；`sys_fork()` 在填完 `ustack_lo/hi/parent` 后 start 子进程；报告线程同改。新增每核 ring3 tick 计数 `user_cpu_ticks[]` 与 `sched_user_cpu_count()`，`Proc` 汇总行加 `usercpus=%u`，启动行加 `Proc : placed cpu hello=.. crash=.. spin=.. fpu=a/b proc=.. demand=.. cow=..`，判据要求双核以上至少 2 个核跑过用户码。
5. **三把锁（本轮稳定性重点）**：
   - `mm_lock`（`mm.c`，IRQ 安全）：帧位图与堆 free_list 原本无锁，用户任务跨核后 `mm_alloc_frame/kmalloc/kfree` 并发会把同一帧发给两个核、或把 free_list 拼坏——症状就是"随机 rip 崩溃"（实测 `EXC v=0x6 err=0 rip=0x3`）。
   - `rq_lock[MAXCPU]`（`sched.c`，每核一把）：`push_tail/unlink/pick_best/runnable_count/排错扫描` 全部入锁，内部拆出 `*_locked` 版本避免自锁。
   - 新原语 `spin_irqsave/spin_irqrestore`（`asm64.asm`、`smp.h`）：存 RFLAGS → cli → 自旋 → 释放时恢复调用者 IF。老的 `smp_lock/smp_unlock` 释放时强制 `sti`，在 ISR 里会错误开中断，不能用于定时器/缺页路径。
6. **探针优先级**：spin/preempt 探针由 `PRIO_LOW` 改 `PRIO_NORMAL`——严格优先级下，一个一直可运行的 NORMAL 用户任务会永久饿死 LOW 内核线程。

**实测（QEMU 11.2.0，TCG，`-m 256`）**

| 规模 | AP 上线 | 每核 tick | 抢占探针 | `usercpus` | Proc 汇总 | 异常 |
|---|---|---|---|---|---|---|
| `-smp 2` | 1/1 | 2/2 | skipped（需 3+ AP） | 2 | PASS | 0 |
| `-smp 4` | 3/3 | 4/4 | **PASS** ticker=7 | 3 | PASS | 0 |
| `-smp 8` | 7/7 | 8/8 | **PASS** ticker=7 | 5 | PASS | 0 |
| `-smp 16` | 15/15 | 16/16 | **PASS** ticker=8 | 5 | PASS | 0 |
| `-smp 96` | 95/95 | **96/96** | **PASS** ticker=11 | 5 | PASS | 0 |

- 4 核长跑 150s、8 核长跑 120s：零异常，`Proc : PASS syscalls=123 faults=1 exit0=7 exitbad=2 badptr=1 fork=2 exec=1 wait=1 demand=1 cow=2 ... frames=16898`（`frames` 与 1.72 完全一致，无泄漏）。
- 跨核证据：`Proc : placed cpu hello=1 crash=2 spin=4 fpu=4/5 proc=5 demand=6 cow=6`——同一批用户任务被撒到 6 个不同核上跑。

**踩坑一：半初始化任务被别的核抢先取走**
`sched_create_task_on()` 原来在返回前就 `rq_push_tail` + IPI。任务钉 cpu0 时 BSP 忙于建任务所以没暴露；一旦投放给 AP，AP 可能立刻取到 `as==0`、`user_rip==0` 的任务 → `EXC v=0x6 err=0 rip=0x3 cs=0x18`（#UD，随即 halt）。修法：create/start 拆分。

**踩坑二：runq 是"创建核写、属主核读"的真共享链，无锁必丢节点**
症状：`Preempt : FAILED ticker=0`，`CPU stats` 里 `cur=4 runq=0`，而调试打印显示该任务 `state=0(RUNNABLE) queued=1 cpu=3 runs=0`——**"在队列里"但链不上，永远不再运行**。根因：创建核 `rq_push_tail` 遍历链尾的同时，属主核在 `pick_best/rq_unlink` 摘头，两边同时改 `next/prev` → 节点丢失。只加 `sched_tick_calls/switches` 计数器 + runq dump 才看清（tick 50 次、切片到期 7 次都正常，问题不在计时器）。

**踩坑三：调试打印会改变时序**
同一配置下加一行 `DBG` kprintf，`Preempt` 从 FAILED 变 PASS（`runq=1`）——这说明是竞态窗口而非逻辑错误，不能靠"加了打印就好了"收工。

**本轮新增的墙（按优先级，未做）**
- `as->refs++` 非原子，靠"一个地址空间同时只被一个任务拥有、迁移只发生在非运行态"这条不变式撑着；真要做实时迁移得换原子指令。
- `percpu[]`/`fpu_slot[]`/`syscall_frame_*[]` 仍按 APIC id 直接下标，id≥256 或 MADT x2APIC 条目被 `& 0xFF` 截断时冲突；需 apic_id → 紧凑序号映射。
- 严格优先级仍会饿死低优先级（本轮靠把探针抬到 NORMAL 绕过），需要老化/CFS 类补偿。
- `cr3` 切换与 TLB shootdown 尚未覆盖"同一地址空间在两个核同时映射"的场景（当前靠 COW/fork 的单属主不变式）。

### 64 位线 Alpha 1.72 进展与阻塞项（2026-12-22 本轮补强：多核上限）

**起因**：真机 CPU 逻辑核数可能远多于 4（现成的 8/16/24/32 线程桌面很常见，服务器到 64/128 线程）。原代码把上限写成 `MAX_CPU 32`，超出的核会被**静默丢弃**——`-smp 48` 实测只报 `present=32`，16 个核根本不上线，且日志里没有任何提示。

**本轮已完成（`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 290,816B，SHA256 `0DA5E680297AA0FDD84AD77BBA79F992B2CEC2FBE62A5A8D84858BA6EFFCF68E`，已归集 `E:\OSDev\OSBuild\myos64.img`）**

1. **`MAX_CPU` 32 → 256**（`acpi.h`）：MADT 枚举表 `cpu_tbl[256]`（每项 12B，共 3KB），覆盖双路服务器 256 线程；`PERCPU_MAX` 本来就是 256（`percpu[256]`、`gdt_tab[7+256*2]`），两侧口径现在一致。
2. **超限可观测**：MADT 解析里"已满"的分支不再直接丢弃，改为 `cpu_skipped++`，新增 `acpi_cpu_skipped()`；启动行变成 `SMP: self=0, present=96, skipped=0`——以后哪台机器被截断，一眼能看见。
3. **实测扩核**（QEMU 11.2.0，TCG）：

| 规模 | 枚举 | AP 上线 | 自检 | 每核 tick | 用户态 | 异常 |
|---|---|---|---|---|---|---|
| `-smp 4` | present=4 | 3/3 | PASS | 4/4 | Proc PASS | 0 |
| `-smp 16` | present=16 | 15/15 | PASS | 16/16 | Proc PASS | 0 |
| `-smp 48`（改前） | **present=32（截断）** | 31/31 | PASS | 32/32 | Proc PASS | 0 |
| `-smp 48`（改后） | present=48 | 47/47 | PASS | 48/48 | Proc PASS | 0 |
| `-smp 64`（改后） | present=64 | 63/63 | PASS | 64/64 | Proc PASS | 0 |
| `-smp 96`（改后） | present=96 | 95/95 | PASS | **96/96** | Proc PASS | 0 |

- 96 核从冷启动到 `Proc : PASS` 用了 **6.1 秒**（含串行唤醒 95 个 AP，每个 `INIT` 保持 10ms，理论下限 ~0.95s），说明"一个核一个核地点"在百核以内还不算瓶颈。
- 截图 `E:\OSDev\myos64\shots\cores96.png`：`cpu=0..95` 全部 `online=1 ipi=9 tlb=4 tick=119~151`，同屏 `Proc : PASS ... cow=2`。
- 日志：`s16.log`/`s48.log`（改前对照）、`n48.log`/`n64.log`/`n96.log`/`v72.log`（改后）、`n4.log`。

**还没做，但真机上"核多"会依次撞到的墙（按优先级）**

- ⬜ **x2APIC（APIC id ≥ 256 或固件已开 x2APIC 模式）**：现在只走 MMIO（`lapic_base`），`x2APIC` 的 MADT 条目里 APIC id 还被 `& 0xFF` 截断。真开 x2APIC 时 MMIO 访问会 `#GP`；>255 逻辑核必须走 MSR（`0x802`/`0x830`）。**双路 128 线程以上机器必做。**
- ⬜ **按逻辑序号而非 APIC id 索引**：`percpu[]`、`fpu_slot[]`、`syscall_frame_*[]` 都直接拿 APIC id 当下标（上限 256）。改成"启动时建 apic_id → 紧凑序号"的映射表，才能彻底摆脱 id 稀疏（真机 APIC id 常常是 0,2,4…不连续）。
- ⬜ **调度均衡**：现在用户任务钉 cpu0（`as_current` 全局），N 核里 1 核干活 N-1 核 idle；核越多浪费越明显。要等 per-core 地址空间记账落地后才能迁移。
- ⬜ **唤醒串行**：`INIT` 10ms + 单个共享 trampoline 页 + 逐个等 ack，是为了正确性（两个 AP 抢同一份栈会炸）。上百核时可改"分批复用 trampoline + 每批多个 SIPI"，属于优化项，不是正确性问题。
- ⬜ **NUMA**：双路以上的内存亲和（SRAT/SLIT）完全没做，跨节点分配会拖性能。
- ⬜ **SMT/大小核调度**：`struct cpu_topo` 已有 package/core/smt/ecore 字段，但只用于打印，还没有"E 核不抢 P 核任务、SMT 兄弟错开"的调度决策。

**这一轮踩到的坑**

- **上限写死且静默截断最危险**：`-smp 48` 全程 PASS、日志全绿，但它只用了 32 个核——不打印 `present` 实际值就永远发现不了。凡是"按硬件规模分配"的表，都要同时打印"期望/实际/丢弃"三个数。
- **`MAX_CPU` 与 `PERCPU_MAX` 两套口径**：一个 32 一个 256，改的时候容易只改一处；现在统一到 256，并注释说明"APIC id 本身仍需 < PERCPU_MAX"。



### 64 位线 Alpha 1.71 进展与阻塞项（2026-12-22 本轮）

**本轮已完成（fork 改写时复制 COW，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 290,816B，SHA256 `33946E5B7E76CD9133A1A567F70FCC028FF737B315F645306BB39FD4B88F6041`，已归集 `E:\OSDev\OSBuild\myos64.img`；新增 `user/p8_cow.asm` 56 行，`paging.c` 958 行 / `user.c` 423 行）**

1. **软件 COW 标志位**：新增 `PG_COW = 1<<10`（PTE 的软件可用位，不用 bit9 `PG_OWNED`，两者语义分开：OWNED 表示"这个帧归我、拆表时要还"，COW 表示"这页只读共享、写时再私有化"）。
2. **帧引用计数表**：`u16 *cow_ref` 懒分配（`mm_total_frames()*2` 字节，64K 帧约 128KB，从内核堆出），`cow_share(pa)` 首次共享记 2、之后 ++（封顶 0xFFFF）。**"1"不落表**——独占帧不进表，省掉创建地址空间时的全表维护。
3. **`pg_release_frame(pa)` 统一释放路径**：`pg_free_subtree()` 里原来直接 `mm_free_frame` 的三处（1G/2M 大页与 4K 叶子）全部改走它：引用数 >1 就减一返回，否则清表项再真正 `mm_free_frame`。所以 `as_destroy()` 不再会因为"还共享着"而提前把帧还给分配器。
4. **`as_clone()` 从复制改成共享**：逐页 `pg_translate` 取父帧，`cow_share + pg_map(child, va, 同一物理帧, (fl & (PG_U|PG_NX)) | PG_OWNED | PG_COW)`，同时 `pg_protect(parent, va, 同样标志)` 把**父侧也降成只读**——谁先写谁先炸，两边都有机会拿到私有副本。空页仍然保持为洞（按需栈在子进程里继续按需）。
5. **写故障私有化 `pg_cow_break(pml4, va)`**：非 COW 页返回 0；否则 `mm_alloc_frame + kmemcpy 4096 + pg_map(RW|U|OWNED) + pg_release_frame(旧帧) + invlpg + cow_copies++`，返回 1。
6. **`user_demand_fault()` 拆成两路**：`err & 1`（保护故障）且 `err & 2`（写）时先试 `pg_cow_break`，成功即 `n_cow++` 并重试指令；不是 COW 页就照旧杀任务（真保护故障）。非保护故障继续走原来的栈窗口按需分页。`pg_query()` 顺手补上（手工走 PML4→PDPT→PD→PT 取 flags），用于诊断与后续 mprotect。
7. **新测试程序 `p8_cow`（56 行 nasm）**：父进程 push `0xAABBCCDDEEFF0011` → `fork` → `wait` 校验 exit=5 → `pop/push/pop` 在**父侧**触发 COW 写 → 比对 magic 仍是自己的值 → 打印 `cow: parent memory intact after child wrote` → exit(0)；子分支把同一槽改成 `0x1122334455667788` 在**子侧**触发 COW → exit(5)。两侧写同一页 = 两次写复制的硬证据；若 fork 只是"共享且可写"，父进程会读到子进程的值并报 `exit(0x95)`。
8. **测试矩阵扩到 9 个程序**：`user_init_tests()` spawn 0,1,2,3,4,5,7,8（hello / crash / spin / fpu_a / fpu_b / proc / demand / cow），判据改为 `syscalls>=120 && faults>=1 && exit0>=7 && exitbad==2 && badptr>=1 && fork>=2 && exec>=1 && wait>=1 && demand>=1 && cow>=2 && ring3ticks>=3`；`Proc` 汇总行追加 `frames=`（`mm_used_frames()`）便于看内存占用。
9. 版本号 `Alpha 1.70 → 1.71`（`kmain.c`），`run64.bat` 注释同步到 1.71。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志）**

| 规模 | COW 写复制 | fork/exec/wait | 按需栈 | FPU 隔离 | 用户态 #PF | 汇总 |
|---|---|---|---|---|---|---|
| `-smp 1` | cow=2 ✅ | fork=2 exec=1 wait=1 | demand=1 | ✅ | 杀 tid=3 | **PASS**（syscalls=123 exit0=7 exitbad=2） |
| `-smp 2` | cow=2 ✅ | 同上 | demand=1 | ✅ | 杀 tid=4 | **PASS**（ring3ticks=66） |
| `-smp 4` | cow=2 ✅ | 同上 | demand=1 | ✅ | 杀 tid=7 | **PASS**（ring3ticks=65） |
| `-smp 4` 长跑 50s | — | — | — | — | — | 零 `CPU EXCEPTION`，`kernel alive.` |

- 关键日志：`Proc : PASS syscalls=123 faults=1 exit0=7 exitbad=2 badptr=1 fork=2 exec=1 wait=1 demand=1 cow=2 ring3ticks=65 frames=16898` / `cow: parent memory intact after child wrote` / `child: exec ok (image replaced in place)` / `parent: fork+exec+wait ok (child exit=7)` / `demand paging: stack page faulted in on demand`。
- 计数口径：`exit0=7` ＝ hello + spinner + fpu_a + fpu_b + proc 父 + demand + cow 父；`exitbad=2` ＝ p5 的子 `exit(7)`（父 wait 收到 7 才算过）+ p8 的子 `exit(5)`；`fork=2` ＝ p5 与 p8 各一次；`cow=2` ＝ p8 父 `push` 与子 `mov` 各触发一次写复制。COW 校验失败会变成 `exit(0x95)`，把 `exitbad` 顶到 3。
- `frames=16898` 里 **16384 帧是 `mm_reserve_range` 给内核堆钉的 64–128MB**，减去它只剩 ~514 帧（约 2MB）承载全部进程地址空间——fork 不再吃帧，这是共享生效的旁证。
- 日志：`E:\OSDev\myos64\c1.log`（smp4）、`c1s1.log`（smp1）、`c1s2.log`（smp2）、`c2.log`（截屏那次）、`c3long.log`（50s 长跑）；截图 `E:\OSDev\myos64\shots\cow.png`。

**已知阻塞项（下一轮起点，按优先级）**

- ⬜ **地址空间 per-core 记账**（仍是最高优先级）：`as_current` 是全局量（BSP 视角），用户任务一律钉在 cpu0；要跨核必须先做"每核 CR3 + 空间在用计数"。
- ⬜ **IOAPIC 中断派发**：PIC 重映射后全屏蔽、定时器走 LAPIC，键盘/磁盘/网卡中断仍未路由到核（需 MADT 的 ISO 重定向）。
- ⬜ **延迟 FPU（lazy FPU）**：现在每 tick/每 syscall 都 `fxsave+fxrstor`，功能正确但固定开销；正式做法 `CR0.TS` + `#NM`。
- ⬜ **COW 的边界还没收口**：① 引用计数表固定按物理帧总数分配，帧数上限提升时表要跟着涨；② `pg_cow_break` 只认 4K 叶子，用户区目前没有 2M/1G 大页，将来放大页要补 huge 拆分；③ COW 页只允许用户态写时私有化，**内核态直接写共享页会 #PF 且当前无人接**（现在内核只在建空间时写用户页，fork 之后不再碰，属于"暂时安全"，做 `copyout`/信号注入前必须先处理）。
- ⬜ **真机验收**：全部 QEMU；拆分恒等大页后的 TLB 行为、MTRR、真机 IOAPIC 都要实机确认。

**这一轮踩到的坑（下一轮别再踩）**

- **`pg_release_frame` 必须先前置声明**：它定义在 COW 块里（文件中部），而 `pg_free_subtree` 在前面就用，C 里没有隐式声明（MSVC 当错误）——文件顶部加 `static void pg_release_frame(u64)` 声明即可。
- **父侧也要降权**：COW 只改子进程的 PTE 是不行的——父进程接着写就会绕过复制、直接改到共享帧。`as_clone` 里必须同时 `pg_protect` 父侧，否则测试能"通过"但数据是错的。
- **"1"不进引用表**：只有发生共享才记 2；独占帧不进表能让建/拆地址空间保持零成本（`as_create` 时不用扫表）。
- **判据别拿 `mm_used_frames()` 的绝对值**：堆预留（16384 帧）永远算在里面，看差值才有意义。
- **`exitbad` 是"预期的非零退出"计数器**：加了新程序就要同步改期望值（这轮 1→2），否则测试会一直 `PENDING` 或误判 PASS。



### 64 位线 Alpha 1.70 进展与阻塞项（2026-12-22 前一轮）

> fork 已在 1.71 改为 COW；本节的"整份复制"描述作为历史记录保留。

**本轮已完成（64 位进程模型：VA 分配器 + 按需分页 + fork/exec/wait，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 290,816B，SHA256 `3FFBCE920AC7459496EBFC8AC1C9FD0A6976B403012D9EB7C2B561904DD1DB72`，已归集 `E:\OSDev\OSBuild\myos64.img`；新增 `user/p0..p7_*.asm` 8 个汇编源共 199 行，`user.c` 413 行 / `paging.c` 831 行 / `sched.c` 740 行）**

1. **用户程序改成真汇编源码 + 表驱动加载**：删掉 1.68 里手写的字节模板，改为 `user\pN_name.asm`（nasm 源码，`BITS 64`），`build.ps1` 逐个 `nasm -f bin` 汇编并生成 `obj\user_progs.h`（`up_0..up_N` + `user_prog_data/len/name/count`）。**文件名前缀 N 就是 exec 的程序号**，脚本会断言编号连续（否则直接报错停构建）。
   - 好处：程序可读、可改、可加；字符串直接在代码页里（R-X 页可读），不再需要单独的数据页。
2. **用户区 VA 分配器**：`as_va_alloc(as, size)` 从 `VA_USER_BASE+0x10000` 向上 bump，4K 对齐，**区间之间留一页保护洞**；`struct addrspace` 增加 `va_next` 与 `reg[48]` 记账表，`as_note_map()` 插入时与上下相邻区间合并（栈一页一页长出来也不会把表吃满），`as_region_flags()` 用来在收紧权限后回写真实 PTE 标志（fork 复制时才知道代码页是 R-X、栈是 RW）。
3. **按需分页（栈）**：`load_image()` 只把栈**顶页**映射好，其余 31KB 留洞；CPL3 的 #PF 在杀任务之前先过 `user_demand_fault(cr2, err)`：要求 `err` 非保护位、是用户访问、`cr2` 落在 `[ustack_lo, ustack_hi)`，才分配零页 + `pg_map(RW|U|OWNED)` + `invlpg`，然后返回让 CPU 重试那条指令；落在窗口外的照旧杀任务。
4. **fork：整份地址空间复制**：`as_clone()` 按 region 逐页 `pg_translate`，只复制**存在**的页（空页保持为洞，于是按需栈在子进程里也还是按需），每页 `mm_alloc_frame + kmemcpy + pg_map`，任一页失败即整体销毁回滚。
   - 子进程的落点由 `isr_syscall` 发布：15 个寄存器入栈后，iret 帧的 RIP 在 `[rsp+120]`、RSP 在 `[rsp+144]`，写进 `syscall_frame_rip/rsp[apic_id]`（同 `fpu_slot` 的按核数组做法），`sys_fork()` 取它当子进程 `user_rip/user_rsp`。
   - 子进程要以 `rax=0` 进 ring 3（这样它从 `int 0x40` 之后继续执行就自然走"我是子进程"分支），新增汇编 `enter_user_rax(rip, rsp, cs, ss, rax)`（第 5 个参数在 `[rsp+40]`）。
5. **exec：原地换镜像**：新地址空间在同侧先建好（`as_create + load_image`）→ `as_switch(nas)` → 换 `t->as` → 销毁旧空间 → 清 FXSAVE 区 → `enter_user()` 直接跳进新程序。当前 syscall 的栈帧就此丢弃，安全的前提是 `TSS.rsp0` 仍指本任务内核栈顶（`sched_apply_as` 保证），下一次陷入从栈顶重新开始。
6. **wait：阻塞收尸**：新增 `TASK_BLOCKED(4)`。`sched_wait_child()` 把 `wait_tid/wait_done=0` 记在父任务上，然后循环"置 BLOCKED → 选下一个任务 → `task_switch`"，被唤醒后重新检查；没有任何可运行任务时 `cpu_idle()` 而不是自旋。子任务在 `sched_exit_current()` 里先把 `wait_status/wait_done` 交给 `parent`，再把父任务**入队并 IPI 唤醒**，之后才走原有的僵尸延迟释放。
7. **修掉一个真 bug：`isr_common` 的返回路径只认内核帧**：原来无条件做 `[rsp+8]==0x18` 的 resync，CPL3 的 5 帧陷阱（CS=0x2B）不匹配，resync 一路 `add rsp,8` 走过 48 字节，`iretq` 就炸在 `#GP`（实测 `EXC v=0xD err=0 rip=0x22032`，正是 `isr_common` 末尾）。现在先看 `[rsp+8] & 3`：非 0 直接跳过 resync 走正常 `iretq`。**1.68 没暴露是因为那时 CPL3 的 #PF 一律杀任务、从不从 `isr_common` 返回。**
8. 版本号 `Alpha 1.69 → 1.70`（`kmain.c`）；`user_init_tests()` 改为创建 7 个程序（hello / crash / spin / fpu_a / fpu_b / proc / demand），报告线程判据换成 `syscalls>=110 && faults>=1 && exit0>=5 && exitbad==1 && badptr>=1 && fork>=1 && exec>=1 && wait>=1 && demand>=1 && ring3ticks>=3`。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志）**

| 规模 | hello / 坏指针 | 用户态 #PF | FPU 交叉污染 | 按需栈 | fork/exec/wait | CPL3 抢占 | 汇总 |
|---|---|---|---|---|---|---|---|
| `-smp 1` | ✅ / 拒绝(-1) | 杀 tid=3 | exitbad 未增（两任务各自正确） | demand=1 成功 | fork=1 exec=1 wait=1（exit=7） | ring3ticks=62 | **PASS** |
| `-smp 2` | ✅ / 拒绝 | 杀 tid=4 | 同上 | demand=1 | 同上 | ring3ticks=65 | **PASS** |
| `-smp 4` | ✅ / 拒绝 | 杀 tid=7 | 同上 | demand=1 | 同上 | ring3ticks=62~63 | **PASS** |
| `-smp 4` 长跑 60s+ | ✅ | 杀 tid=7 | 同上 | demand=1 | 同上 | — | 零 `CPU EXCEPTION`，`kernel alive.` |

- 关键日志：`Proc : PASS syscalls=118 faults=1 exit0=6 exitbad=1 badptr=1 fork=1 exec=1 wait=1 demand=1 ring3ticks=63` / `demand paging: stack page faulted in on demand` / `child: exec ok (image replaced in place)` / `parent: fork+exec+wait ok (child exit=7)` / `User fault : tid=7 vec=14 err=7 cr2=0xdead0000 -> killed (core alive)`。
- 计数口径：`exit0=6` ＝ hello + spinner + fpu_a + fpu_b + proc 父 + demand；`exitbad=1` 就是被 exec 换过的子程序 `exit(7)`（父进程用 wait 收到 7 才算过），FPU 校验失败会是 `exit(0x99)` 把 `exitbad` 顶到 2。
- 日志：`E:\OSDev\myos64\p2.log`（smp4）、`p3s1.log`（smp1）、`p3s2.log`（smp2）、`p4long.log`（60s 长跑）；截图 `E:\OSDev\myos64\shots\proc.png`。

**已知阻塞项（下一轮起点，按优先级）**

- ✅ **fork 改 COW**：已在 1.71 完成（`PG_COW` + 引用计数 + `pg_cow_break`），本节"整份复制"的描述仅作为历史记录。
- ⬜ **地址空间 per-core 记账**：`as_current` 仍是全局量（BSP 视角），所以用户任务一律钉在 cpu0；要跨核必须先做"每核 CR3 记账 + 空间在用计数"。
- ⬜ **IOAPIC 中断派发**：PIC 重映射后全屏蔽、定时器走 LAPIC，键盘/磁盘/网卡中断仍未路由到核（需 MADT 的 ISO 重定向）。
- ⬜ **延迟 FPU（lazy FPU）**：现在每 tick/每 syscall 都 `fxsave+fxrstor`，功能正确但固定开销；正式做法 `CR0.TS` + `#NM`。
- ⬜ **真机验收**：全部 QEMU；拆分恒等大页后的 TLB 行为、MTRR、真机 IOAPIC 都要实机确认。

**这一轮踩到的坑（下一轮别再踩）**

- **`isr_common` 的 resync 不能用在 ring3 帧上**：CS 低两位非 0 时 5 帧会被 resync 走过，`iretq` 直接 `#GP`。凡是"要从异常处理程序正常返回 CPL3"的新功能（按需分页、信号、单步），先检查返回路径的 CPL 分支。
- **fork 的子进程落点不能靠 `t->user_rip`**：那是建任务时的初值，运行中早就变了；必须从 syscall 帧里取当前 RIP/RSP（`[rsp+120]`/`[rsp+144]`）。
- **`as_va_alloc` 与 `as_map_alloc` 是两件事**：前者只发号，后者才建 PTE；漏了后者就是"地址有了、页不存在"，表现为第一次访问就 #PF。
- **`build.ps1` 里程序号必须连续**：`user/pN_*.asm` 的 N 是 exec 用的 id，缺号会让 `user_prog_count` 与实际表错位，脚本已加断言。

### 64 位线 Alpha 1.69 进展与阻塞项（2026-12-22 上一轮）

**本轮已完成（64 位 用户态 FPU/SSE 上下文隔离，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 253,952B，SHA256 `462AA0DB549E8F94BF5E305B34ACE933C30F24DCDDD1BE2AAB80E228D56DA35F`，已归集 `E:\OSDev\OSBuild\myos64.img`；`user.c` 370 行 + `user.h` 36 行 + `asm64.asm` 742 行 + `sched.c` 672 行）**

1. **每任务 FPU 现场（`sched.h` / `sched.c`）**：`struct task` 尾部再追加 `fpu`（16 字节对齐的 512B FXSAVE 区）与 `fpu_raw`（原始分配指针）；`sched_create_task_on()` 里 `kmalloc(512+16)` 后向上对齐到 16、清零，分配失败即放弃建任务（宁可不建，不留半套现场）。内核线程同样有区，切到内核/idle 时槽位写 0、桩里跳过，不浪费指令。
2. **汇编桩里成对保存/恢复（`asm64.asm`）**：新增全局表 `void *fpu_slot[MAXCPU]`（按 APIC id 索引，汇编用 `[rel fpu_slot + id*8]` 取，**刻意没动 `struct percpu` 的 `%gs` 偏移**，避免牵动全部既有偏移）。
   - `isr_lapic_timer`：8 个通用寄存器入栈后、`call sched_tick` 之前 `fxsave`；`sched_tick` 返回后、`mov rsp,rbp` 之前 `fxrstor`（scratch 只用已存栈的 r10/r11/rcx）。
   - `isr_syscall`：15 个寄存器入栈后、`mov rcx,rax` 之前 `fxsave`；返回值写回 rax 槽之后、`pop` 之前 `fxrstor`。
   - `sched_apply_as()` 每次切换前把 `fpu_slot[t->cpu]` 指向当前任务的区，所以"切谁就装谁的 xmm"，不需要在 `task_switch` 里逐字段搬。
3. **`SYS_FPU0`（系统调用 5）探针**：直接把**内核保存的那份 FXSAVE 镜像**里 XMM0 读出来（FXSAVE 布局 XMM0 在字节 160 = 第 20 个 qword），返回给用户态。这样"探针读到的值"与"硬件真实 xmm0"互为对照，也能顺带证明 FXSAVE 区被正确填过。
4. **两个 FPU 用户任务做交叉污染测试**：新增 `prog_fpu_tpl[80]`——`mov rax, magic` → `movq xmm0, rax` → 循环 50 次 `push rcx / int 0x40 yield / pop rcx / dec / jnz`（每次 yield 都必然被别的任务抢占或轮转）→ `SYS_FPU0` 回读 → 与 magic 比对：相等 `exit(0)`，不等 `exit(0x99)`。两个任务分别种 `0x3FF0000000000000`（1.0）与 `0x4008000000000000`（3.0），**只要有一方被对方的现场覆盖就必然 exitbad**。
5. **退出计数二分（`user.h` / `user.c`）**：原 `exits` 计数拆成 `exit0`（正常 0 退出）/ `exitbad`（非 0 退出），FPU 校验失败会精确落进 `exitbad`；报告线程判据改为 `syscalls>=100 && faults>=1 && exit0>=4 && exitbad==0 && badptr>=1 && ring3ticks>=3`（4 个 0 退出 = hello + 两个 FPU 任务各 1 + spinner；crasher 走 #PF 不计入）。
6. **顺带修掉一个真 bug：用户栈只有一页**：`U_STACK_SZ` 是 0x2000（8KB），但 `as_map_alloc()` 只映射一页，`rsp` 初值却给到 `U_STACK_OFF+0x2000-16` —— 第一次 push 就落在未映射页（`#PF err=6 cr2=0x8000009fe8`）。1.68 的 hello/crash/spinner 恰好不压栈才没暴露，FPU 程序一 `push rcx` 立刻炸。现按 `U_STACK_SZ/4096` 逐页 `as_map_alloc`，栈顶之下的页全在。**判据：`err=6` + `cr2=栈顶-8` 就是"栈没铺满"。**
7. **报告线程改成轮询 + 让出**：原固定 `udelay(900ms)` 在 FPU 探针（约 109 次系统调用）跑完前就打印，导致 `PENDING`；现每 10ms 轮询一次并先 `sched_yield()` 让出时间片，满足判据即 PASS，1 秒内出结果（原来 3.25 秒才够，因为报告线程自己独占整片时间）。
8. 版本号 `Alpha 1.68 → 1.69`（`kmain.c`）。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志）**

| 规模 | 打印 hello | 坏指针 | 用户态 #PF | FPU 交叉污染 | CPL3 抢占 | 汇总 |
|---|---|---|---|---|---|---|
| `-smp 1` | ✅ | 拒绝（-1） | 杀 tid=3，核存活 | 两个任务各 50 次 yield 后 xmm0 各自正确（exitbad=0） | ring3ticks=65 | **PASS** syscalls=109 faults=1 exit0=4 exitbad=0 badptr=1 |
| `-smp 2` | ✅ | 拒绝 | 杀 tid=4，核存活 | 同上（exitbad=0） | ring3ticks=66 | **PASS** 同上 |
| `-smp 4` | ✅ | 拒绝 | 杀 tid=7，核存活 | 同上（exitbad=0） | ring3ticks=66 | **PASS** 同上 |
| `-smp 4` 长跑 72s | ✅ | 拒绝 | 杀 tid=7 | exitbad=0 | — | 零 `CPU EXCEPTION`，`kernel alive.` |

- 关键日志：`Ring3 : PASS syscalls=109 faults=1 exit0=4 exitbad=0 badptr=1 ring3ticks=66` / `Ring3 : hello tid=6 crasher tid=7 spinner tid=8 fpu tid=9/10 (cpu0)` / `User fault : tid=7 vec=14 err=7 cr2=0xdead0000 -> killed (core alive)`；同屏仍有 `Timer : PASS (4/4 cores ticked)`、`Preempt : PASS`、`kernel alive.`，无任何 `CPU EXCEPTION`。
- 日志：`E:\OSDev\myos64\f4.log`（smp4）、`f5s1.log`（smp1）、`f5s2.log`（smp2）、`f6long.log`（72s 长跑）；截图 `E:\OSDev\myos64\shots\fpu.png`。

**已知阻塞项（下一轮起点，按优先级）**

- ✅ ~~**进程模型收尾**~~：1.70 已落用户区 VA 分配器（bump + region 合并 + 保护洞）、按需分页栈、`fork/exec/wait` 闭环；剩 COW 与 per-CPU 地址空间记账（见 1.70 章节）。
- ⬜ **FPU 延迟换入（lazy FPU）**：现在是"每次定时器/系统调用都 `fxsave`+`fxrstor`"，功能正确但每 tick 多花两次 512B 存取；正式做法是 `CR0.TS` + `#NM` 惰性切换，只有真用 FPU 的任务才付代价（32 位主线同样欠这一层）。
- ⬜ **IOAPIC 中断派发**：PIC 重映射后全屏蔽、定时器走 LAPIC，键盘/磁盘/网卡中断仍未路由到核（需 MADT 的 ISO 重定向）。
- ⬜ **真机验收**：全部 QEMU；拆分恒等大页后的 TLB 行为、MTRR、真机 IOAPIC 都要实机确认。
- ⬜ **4K 分页后续**：NX 已开但按需置位；`pg_protect` 是整条 PTE 覆盖写，调用方必须自带 `PG_OWNED`。

**这一轮踩到的坑（下一轮别再踩）**

- **`as_map_alloc()` 一次只映射一页**：`U_STACK_SZ` 写 8KB 却只映 1 页，栈顶第一次 push 就 #PF。凡"区间大小"与"页数"分开写的常量，必须按页数循环映射。
- **`fpu_slot` 别再往 `struct percpu` 里塞**：percpu 字段偏移被汇编按 `%gs+off` 硬编码使用，加字段会牵动一大片；用独立的 `fpu_slot[MAXCPU]` 按 APIC id 索引，汇编侧一行 `[rel fpu_slot + rax*8]` 就够。
- **定时器桩里的 scratch 寄存器只能挑"已经压栈的"**：桩在 `fxsave` 前已保存 r10/r11/rcx，用它们做地址计算安全；用了未保存的寄存器（如 rax）会把用户态值带进 #PF 现场。
- **固定 `udelay` 的报告线程会把测试等成 `PENDING`**：轮询 + 主动 `sched_yield()` 才可靠，否则报告线程自己吃掉整片时间、被观测的任务根本没机会推进。

### 64 位线 Alpha 1.68 进展与阻塞项（2026-12-22 上一轮）

**本轮已完成（64 位 ring3 + 系统调用地基，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 245,760B，SHA256 `4A92E0F82B64C86266616B008CF67399E5909DFA47DB924FB8A13308B1E15144`，已归集 `E:\OSDev\OSBuild\myos64.img`；新增 `kernel/user.c` 300 行 + `user.h` 31 行）**

1. **用户段 + ring3 入口**：GDT 在低索引固定加两条 DPL3 描述符——`0x28` 用户代码（access 0xFA）、`0x30` 用户数据（0xF2）；TSS 区整体后移到索引 7（`GDT_TSS_OFF 5→7`，`tss_selector()` 全部由它推导，其余代码零改动）。新增 `user_code_selector()/user_data_selector()` 与汇编 `enter_user(rip,rsp,cs,ss)`：压 `SS/RSP/RFLAGS/CS/RIP` 后 `iretq` 进 CPL3，RFLAGS 强制 IF=1。
   - **`enter_user` 故意不碰 `%gs`**：在长模式下用用户选择子 `mov gs,ax` 会把 `IA32_GS_BASE` 写成 0，`this_cpu()` 立刻变 0，回内核第一条指令就崩。percpu 指针留在 MSR 里，等真正的 swapgs 版本再换。
2. **系统调用门 `int 0x40`（向量 64）**：IDT 该向量单独设成 `0xEE`（present/DPL3/中断门），`isr_table[64]` 指向专用汇编桩 `isr_syscall`（不能用 `isr_common`：它的返回路径按"内核 3 帧"重同步，遇到 ring3 的 5 帧会跑偏）。
   - 桩保存 15 个寄存器 → `rcx=nr, rdx=a1, r8=a2` 调 C 的 `syscall_handler()` → 返回值写回保存的 rax 槽 → `iretq` 自动按 CPL 弹 5 帧。
   - 已实现 4 个调用：`1 write(fd=用户指针,len)`、`2 exit(code)`、`3 yield`、`4 gettid`。
3. **用户指针校验（防"用户态指针打死内核"）**：新增 `pg_user_range(pml4,va,len)`，逐页检查落在 `VA_USER_BASE..VA_USER_LIMIT` 且 P=1、U=1（大页也算通）；`write` 校验失败直接返回 -1 并计数，绝不去读用户给的野指针。
4. **用户态故障只杀任务，不停核**：`isr_handler` 入口先判 `frame+144`（CS）的 CPL，`CPL==3` 且向量 <32 就进 `user_fault_exit()`——打印一行 `User fault : tid=.. cr2=.. -> killed (core alive)`，然后 `sched_exit_current()`；内核态故障保持原停机逻辑。
5. **调度器接上地址空间（`sched.c`）**：`struct task` 尾部追加 `as / kstack_top / user_rip / user_rsp / user / exit_code`（`stack_top` 仍在 offset 16，`task_switch` 契约不变）。
   - `sched_apply_as()` 在每次 `task_switch` **之前**做两件事：用户任务写 `percpu.tss.rsp0 = kstack_top`（ring3→ring0 落栈点），并 `as_switch()` 切 CR3（同空间跳过写 CR3，省一次 TLB flush）。
   - `sched_create_user_task()` 建任务；`sched_exit_current()` 负责：置 DEAD → 先 `as_switch(kernel)` 再 `as_destroy(as)` → 描述符挂到本核 `percpu.zombie` **延迟释放**（真正的 `kfree` 发生在该核下一次切到别的任务时，那时肯定不在这个栈上）→ 选下一个任务、`sti` 之后才允许 hlt 等活。
6. **CPL3 抢占（这次专门验的一条）**：`IPI_RET` 原来只认内核 3 帧（`[rsp+8]==0x18`），ring3 被定时器打断时是 5 帧，旧逻辑会直接 park 核。现改为：CS 低两位==3 且选择子==0x28 时走用户分支（只清洗 RFLAGS，不清 RIP），`iretq` 自己弹 5 帧。`sched_tick` 另加 `sched_user_tick_count()`：统计"落在 CPL3 的 tick 数"，这是抢占真的发生过、并且真的恢复回用户态的直接证据。
7. **启动自检（三个用户任务 + 一个报告线程，都钉在 cpu0）**：
   - `hello`：先用**坏指针 0x100000** 调 write（必须被拒、无输出、badptr+1）→ 再用合法指针打印 `hello from ring3` → `exit(0)`；
   - `crasher`：打印一行后向 `0xDEAD0000`（内核恒等映射区，P=1/U=0）写 → #PF err=7 → 被杀；
   - `spinner`：用户态跑 `0x08000000` 次空循环（约 0.2s）再 exit，专供定时器在 CPL3 打断它；
   - 代码/数据页在拷贝完成后 `pg_protect` 收紧成 R-X / R--，栈页保持 RW，正好用上 1.67 的 4K 权限位。
8. 版本号 `Alpha 1.67 → 1.68`（`kmain.c`）；`run64.bat` 参数不变。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志）**

| 规模 | 用户态写 | 坏指针 | 用户态 #PF | 用户任务抢占 | 汇总 |
|---|---|---|---|---|---|
| `-smp 1` | 打印成功 | 拒绝（-1） | 杀 tid=3，核存活 | ring3ticks=17 | **PASS** syscalls=5 faults=1 exits=2 badptr=1 |
| `-smp 2` | 打印成功 | 拒绝 | 杀 tid=4，核存活 | ring3ticks=18 | **PASS** 同上 |
| `-smp 4` | 打印成功 | 拒绝 | 杀 tid=7，核存活 | ring3ticks=18 | **PASS** 同上 |

- 关键日志：`Ring3 : PASS syscalls=5 faults=1 exits=2 badptr=1 ring3ticks=18` / `hello from ring3` / `ring3: about to fault on purpose` / `User fault : tid=7 vec=14 err=7 cr2=0xdead0000 -> killed (core alive)`；同屏仍有 `Timer : PASS (4/4 cores ticked)`、`Preempt : PASS`、`kernel alive.`，无任何 `CPU EXCEPTION`。
- 日志：`E:\OSDev\myos64\r3c.log`（smp4）、`r3c1.log`（smp1）、`r3c2.log`（smp2）；截图 `shots\ring3.png`。

**已知阻塞项（下一轮起点，按优先级）**

- ⬜ **用户态之后的「进程」收尾**：用户任务目前手工造镜像、固定 3 页 VA，缺用户区 VA 分配器、`fork/exec/wait`、按需分页/COW；`as_current` 仍是 BSP 视角，用户任务因此钉在 cpu0（跨核必须先做"地址空间在用"跟踪 + 每核 CR3 记账）。
- ✅ ~~**上用户态前的 FPU/SSE 现场**~~：1.69 已补每任务 512B FXSAVE 区 + 定时器/系统调用桩成对 `fxsave/fxrstor` + `SYS_FPU0` 回读探针，双任务交叉污染实测 exitbad=0（32 位主线仍欠这一层）。
- ⬜ **IOAPIC 中断派发**：PIC 重映射后全屏蔽、定时器走 LAPIC，键盘/磁盘/网卡中断仍未路由到核。
- ⬜ **真机验收**：全部 QEMU；拆分恒等大页后的 TLB 行为、MTRR、真机 IOAPIC 都要实机确认。
- ⬜ **4K 分页后续**：NX 已开但按需置位；`pg_protect` 现在是整条 PTE 覆盖写，调用方必须自己带上 `PG_OWNED`（见踩坑）。

**这一轮踩到的坑（下一轮别再踩）**

- **MBR 装载窗口写死 256 扇区（128KB），本轮把内核顶出窗外**：`.rdata/.data` 长大之后 `.data` 落到 VA 0x30000（正好是窗口末尾），全机全局变量（IDT/GDT/percpu）一个字节都没装进来 → kmain 第一条打印都没出就三重故障、QEMU 静默退出、串口 0 字节。`TOTAL_SEC 256→1024`（512KB，止于 0x90000，不碰 EBDA）。**判据：串口零字节 = 先怀疑镜像没装全，不要先怀疑代码。**
- ** 用户选择子不能往 `%gs` 里塞**：会清零 `IA32_GS_BASE`，`this_cpu()` 变 0。
- **`IPI_RET` 不认 5 帧**：ring3 被 tick 打断时按旧逻辑走 `%%bad` 直接 park 核，表现为"用户任务跑一会儿整机不动、percpu.online=0"。凡是在 ring3 可能发生的向量，返回路径都要按 CPL 分支。
- **`exit()` 的计数必须在切换前加**：`sched_exit_current()` 永不返回，写在后面永远不执行（第一版就出现 `exits=1` 而非 2）。
- **`pg_protect` 是整条 PTE 覆盖写**：漏带 `PG_OWNED` 会让 `as_destroy` 不回收物理帧（内存慢慢漏），收紧权限时记得带上。

### 64 位线 Alpha 1.67 进展与阻塞项（2026-12-22 上一轮）

**本轮已完成（64 位，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 212,992B，SHA256 `8FCC26AEE570DA89E072416DC8FCC7CEA288262811E9677A045A2C665E5D80FF`，已归集 `E:\OSDev\OSBuild\myos64.img`；源码 `kernel/paging.c` 658 行 + `paging.h` 78 行）**

1. **4 KiB 分页层（原 64 位第一号地基阻塞项，已清）**：`paging.c` 在启动基线的 4 个 1GB PDPT 大页之上补齐真正的四级页表。
   - `pg_map / pg_unmap / pg_protect / pg_translate`：4K 粒度映射、解除、改属性、软件查表；沿路遇到 1GB / 2MB 大页**按需就地拆分**（1G→512×2M→512×4K），拆分后恒等关系与标志位逐项继承。
   - `pg_flush`：本地 `invlpg`；若改的是内核共享页表，追加 `smp_shootdown_all` 跨核失效（APs 已上线时实测走通）。
   - 计数器 `tables / maps4k / split1G / split2M / map / unmap / pf` 全量可查，随启动日志与自检输出。
2. **按进程地址空间**：`struct addrspace` + `as_create / as_destroy / as_switch / as_map_alloc`。
   - 用户区放在 **PML4 slot 1（512GiB–1TiB，`VA_USER_BASE=0x8000000000`）**，与内核 slot 0 的 0–4GB 恒等映射彻底分开；创建时只复制内核半区，用户半区独立，所以 CR3 切换不会丢内核代码/堆/LAPIC。
   - `PG_OWNED`（PTE 软件位 9）标记"这页归我"，`as_destroy` 递归回收页表帧与自有物理帧；销毁**先切回内核 CR3 再释放**（否则释放正在使用的 PML4 会在下一条取指缺页）。
3. **#PF 恢复（进程隔离的底座）**：每核 `fault_jmp` + 汇编 `pg_try_begin / pg_try_resume`（setjmp/longjmp 语义，保存 rsp/rbp/rbx/rsi/rdi/r12-r15 与**显式返回地址**）。
   - `pg_probe_write()` 以此做"受控写"：命中缺页则原地回到调用点返回 -1，内核继续跑，不再一缺页就停机。
   - 恢复前用 **cr2 落在保护页范围内**自证，避免把无关缺页当探针吞掉；故障处理器内**不做任何打印/加锁**（打印会动栈，实测会把返回地址槽写坏，见踩坑）。
4. **帧分配与堆区间隔离**：新增 `mm_reserve_range()`，`mm_init()` 把堆 64–128MB 从帧位图钉死（否则第一个页表帧会落进 kmalloc 的堆里）；`uptr` 由 `unsigned long` 改为 64 位（LLP64 下 long 只有 32 位，指针强转会被截断）。
5. **启动自检四项（进 `pg_selftest`，在 SMP 起来之后跑，跨核失效是真跑）**：①1G→2M→4K 拆页后写入/回读校验；②恒等映射完好（code 0x20000 / heap 0x4000000 / LAPIC 0xFEE00000）；③unmap 后受控写必须 #PF 并被恢复（校验 cr2/err）；④独立地址空间里 3 页映射 + 同帧双 VA 别名（写别名读到同值，证明是 4K 粒度而非大页）+ 拆中间页后缺页恢复 + 销毁退回帧数。
6. **两处 ABI 修正（本轮踩坑后修）**：`head.asm` 进 `kmain` 前补 `push 0` 造出"像被 call 进来"的栈（RSP%16==8），`trampoline.asm` 进 AP 的 C 入口同样处理；否则 MSVC 用 `movaps` 写对齐槽时直接 #GP（第一版就崩在 `movaps [rsp+30h],xmm6`）。
7. 版本号 `Alpha 1.66 → 1.67`；`run64.bat` 参数不变（`-smp 4` + D 盘 QEMU）。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志）**

| 规模 | 拆页 | 恒等映射 | unmap+#PF | 地址空间+别名 | 汇总 | 35s 稳定性 |
|---|---|---|---|---|---|---|
| `-smp 1` | PASS | PASS | PASS（probe=-1, cr2=0x38000000, err=2） | PASS | **PASS** | 无 EXC，持续运行 |
| `-smp 2` | PASS | PASS | 同上 | PASS | **PASS** | 无 EXC，持续运行 |
| `-smp 4` | PASS | PASS | 同上 | PASS | **PASS** | 无 EXC，持续运行 |

- 关键日志行：`split 1G->2M->4K : PASS va=0x38000000 -> pa=0x100000` / `identity intact : PASS` / `unmap + #PF : PASS probe=-1` / `addrspace+alias : PASS` / `Paging test : PASS tables=2 maps4k=0 split1G=1 split2M=1 pf=2` / `kernel alive.`
- 日志：`E:\OSDev\myos64\pg_stab_smp1.log`、`pg_stab_smp2.log`、`pg_stab_smp4.log`。

**已知阻塞项（下一轮起点，按优先级）**

- ✅ **用户态（ring3）+ 系统调用**（Alpha 1.68 已完成）：用户段 DPL3、`int 0x40` DPL3 门、用户指针校验、用户态 #PF 杀任务不停核、CPL3 抢占可恢复，见本轮 1.68 章节。
- ⬜ **4K 分页的后续**：用户区 VA 分配器（当前测试用固定地址）、按需分页/COW、`as_current` 目前是 BSP 视角需改成 per-core、NX 已开但只有按需使用时才置位。
- ⬜ **IOAPIC 中断派发**：PIC 已重映射并全屏蔽，定时器走 LAPIC；键盘/磁盘/网卡中断尚未路由到核。
- ⬜ **真机验收**：全部在 QEMU 验证，仍需实机确认（尤其拆分内核恒等大页后的 TLB 行为与真机 MTRR 交互）。
- ⬜ **抢占的后续打磨**：不保存 FPU/SSE 现场（上用户态前必须补 `fxsave/fxrstor`）；时间片未按优先级加权。

**这一轮踩到的坑（下一轮别再踩）**

- **1G 拆 2M 时新条目必须带 `PS`**：漏了 PS 就被当成"指向页表的指针"，物理 0 + i*2M 被当页表读，下一条取指直接三重故障（现场无任何 EXC 输出，只有 QEMU 提前退出）。
- **内核入口栈对齐**：`jmp kmain` 让 RSP 16 字节对齐，MSVC 按"call 进来"（RSP%16==8）生成代码，一用 `movaps` 就 #GP，RIP 落在函数中段的 movaps 上，极易误判成页表问题。
- **不要在 #PF 处理器里 kprintf 再 longjmp**：打印会用到故障现场之上的栈，实测把保存的返回地址槽写成 0x20（空格），恢复后跳到 0x20 触发 #GP；恢复路径只记录、不打印，报告交给探针返回后做。
- **释放地址空间前先切走 CR3**：`as_destroy` 里先 `as_switch(kernel)` 再释放页表帧。

### 64 位线 Alpha 1.66 进展与阻塞项（2026-12-22 上一轮）

**本轮已完成（64 位，`E:\OSDev\myos64`，产物 `myos64.img` 1,049,088B / `kernel.bin` 176,128B，SHA256 `EE1BEED5728A24D928A4FE6B1163DD25D08AD1AF53EB2C4481CD9B0345D51299`）**

1. **抢占式切换落地（原第一号阻塞项已清）**：定时器不再只记账，而是**在中断里直接换栈**——`sched_tick()` 由 `isr_lapic_timer` 调用，时间片（`task->slice`，5 tick = 50ms）耗尽就地把 CPU 交给下一个可运行任务。被打断任务的现场原样留在中断帧里，恢复后从 `mov rsp, rbp` 原路 `iretq` 回去，所以**"任务保存帧"与"中断帧"并不需要合并成同一种格式**（上一轮评估认为必须统一，实测用"中断里嵌套一层调度"即可，改动从"重写帧布局"缩到约 60 行）。
   - 关键三处：① 定时器桩多压一个 `rbp` 当帧指针（`mov rbp,rsp / and rsp,-16 / sub rsp,32 / call sched_tick / mov rsp,rbp`），既满足 Win64 的 16 字节栈对齐，又能在换栈回来后精确复原；② 新任务入口改由汇编 `task_start`（`sti; call rbx`）引导，否则**从中断里首次切入的新任务会继承中断门的 IF=0，永远收不到 tick**；③ `sched_tick` 用**现场自证**代替调度锁——`read_rsp()` 落在 `cur->stack .. +16K` 之外就说明中断打在 `sched_switch_to` 中途（RSP 还属于旧任务），直接放弃本次抢占；无锁、无竞态、无标志位残留。
2. **抢占验收探针（进启动自检）**：同一个 AP 上同时挂 `spin_thread`（**永不 yield**）与 `preempt_thread`（每轮 yield）。纯合作式调度下后者只会跑 1 次就饿死；本轮实测 `preempt tick 1..5` 全出、400ms 内 7 次，打印 `Preempt : PASS  spin=1284892 ticker=7`。`-smp 3` 及以上生效，核数不足打印 `skipped`，不影响判据。
3. **`task_switch` 初始帧布局修正**：原初始帧把返回地址写在最高地址槽、8 个寄存器槽全填 0，靠"反正都是 0"蒙对；本轮要把入口放进 `rbx` 槽才暴露镜像顺序是反的（`*--sp` 由高往低写，`pop` 由低往高读），修正后帧布局与注释一致，消除下一次改动的陷阱（首次回归即全线 `#UD`、`RIP=0x3`，就是这个）。
4. 版本号 `Alpha 1.65 → 1.66`；`run64.bat` 不变（`-smp 4` + D 盘 QEMU 路径）。

**实测（QEMU 11.2.0，默认 CPU 模型，串口日志 + 帧缓冲截图）**

| 规模 | SMP 自检 | 每核定时器 | 抢占探针 | 备注 |
|---|---|---|---|---|
| `-smp 1` | PASS（0 AP，优雅退化） | 1/1 核 ticked | skipped | 无 AP 不开探针 |
| `-smp 2` | 1/1 | 2/2 | skipped | — |
| `-smp 4` | 3/3 | 4/4（46~48 tick / 400ms） | **PASS，ticker=7** | 主测规模 |
| `-smp 8` | 7/7 | 8/8（48~52 tick） | **PASS，ticker=7** | 8 核逐核都在 tick |

- 回归：`-smp 1/2/4/8` 各跑 2 次共 8 次，全部 `self-test PASS` + `Timer PASS` + `Preempt PASS/skipped`，零 `EXC`、零 halted、零提前复位。
- 判据三行不变：`SMP: self-test PASS` + `Timer : PASS (N/N cores ticked)` + `kernel alive`；抢占追加 `Preempt : PASS`。
- 串口日志：`E:\OSDev\myos64\preempt_1.66.log`；截图：`E:\OSDev\myos64\shots\preempt64.png`（含 Preempt PASS 全文）。

**已知阻塞项（下一轮起点，按优先级）**

- ✅ **4KB 分页**（原最硬的一块地基，Alpha 1.67 已完成）：四级页表、按进程地址空间、#PF 恢复全部落地，见本轮章节。
- ⬜ **用户态（ring3）+ 系统调用**：每核 TSS 与 `rsp0` 已就位，缺用户段描述符、IDT 门 DPL、`syscall/sysret` 通路。
- ⬜ **IOAPIC 中断派发**：PIC 已重映射并全屏蔽，定时器走 LAPIC；键盘/磁盘/网卡中断尚未路由到核。
- ⬜ **真机验收**：本轮全部在 QEMU 验证。抢占依赖"中断里换栈"，与真机中断栈语义一致，但仍需实机确认（尤其 IST 与 NMI 下的栈切换）。
- ⬜ **抢占的后续打磨**：暂不保存 FPU/SSE 现场（内核线程不用浮点，上用户态前必须补 `fxsave/fxrstor`）；优先级只参与选任务/选核，时间片尚未按优先级加权。

**这一轮踩到的坑（下一轮别再踩）**

- **用标志位挡中断，会在整个换栈期间一直挡着**：`in_sched` 标志在 `task_switch` 前置 1，但清除它的代码要等**旧任务**被恢复才执行，于是新任务整个运行期 tick 全被忽略（实测 ticker 永远为 0，`Timer` 却是 PASS，极具迷惑性）。正解是不用标志，改用**可自证的现场检查**（RSP 是否在本任务栈内）。
- **`*--sp` 的写入顺序与 `pop` 顺序相反**：栈由高往低长，先写的在高地址＝后弹出。初始帧必须按"返回地址 → rbx → rbp → … → r15"的顺序写，才能对上 `pop r15 … pop rbx; ret`。
- **从中断里首次切入新任务必须显式 `sti`**：中断门清 IF，新任务继承的是门内那一刻的 RFLAGS，不开中断就再也不会被 tick。


## 附录 C：64 位内核 + 内核瘦身（2026-12-20 用户新增硬要求）

**用户原话要点**：①内核要能支持 64 位；②内核里只保证基础核心；③其他非必要功能按实际情况拆成独立单个程序；④目的是**尽量减少内核崩溃**。

登记为台账 **#55~#58**：

| # | 需求 | 状态 | 说明 |
|---|---|---|---|
| 55 | **内核支持 64 位（长模式）**，并支持到该位宽可寻址的最大内存 | 🟡 | 现状：64 位长模式内核试验已跑通 SMP/TSS/IST，1.56 接通 VBE 帧缓冲（LFB 出字 + 滚动）；桌面/窗口/输入/应用模型待做；32 位侧已支持 PAE 前的常规分页 |
| 56 | **内核只保留基础核心**，其余全部拆为独立用户态程序 | 🟡 | 已拆出：`dwm.exe`（界面合成）、`SystemVersion.exe`（关于）；`cmd.exe` 命令提示符仍在内核 `console.c`、任务管理器仍内联 `tm2.c`，未独立成进程；待拆见下表 |
| 57 | **用户态崩溃不得拖死内核**：进程崩溃只回收该进程，可重启；内核仅做最小 panic 上报 | ⬜ | 依赖 58 的进程隔离能力 |
| 58 | **64 位与 32 位双构建共存**：32 位镜像保持可启动，64 位独立产物 | ⬜ | 同一套源码，`makefile` 分目标；API 层做位宽抽象 |

### C.1 64 位迁移路线（分四步，每步可独立验收）

| 步 | 内容 | 验收标准 |
|---|---|---|
| **C1** | 引导期 CPUID 检测 + 32→64 切换：临时页表（PML4→PDPT→PD→PT，映射前 1GB 恒等）、`CR4.PAE`、`EFER.LME`、`CR0.PG`、远跳转进 64 位、加载 64 位 GDT/IDT | 64 位下能进内核 `kmain64()` 并往串口打印一行 |
| **C2** | 64 位中断/异常 + 物理内存管理 + 分页（4 级页表，映射全部可用 RAM） | 64 位下响应键盘中断、能读写 4GB 以上内存 |
| **C3** | 系统调用门改 `syscall/sysret`（或 `int 0x80` 兼容保留），把现有 `edx=33..38` 全部搬到 64 位 ABI | `dwm.exe` 以 64 位进程跑起来并出画面 |
| **C4** | 文件系统、网络栈、驱动框架迁到 64 位；32 位构建同步保留 | 两套镜像都能启动到桌面 |

**内存上限目标**：32 位侧用 **PAE（36 位物理地址，理论 64GB）**，内核虚拟地址仍需高位映射窗口；64 位侧直接支持主板/芯片组实际上限（≥ 主板 DIMM 容量），页表与 `kmalloc` 都要 64 位化。

### C.2 内核里"留什么"（最小核心，共 6 块）

| 保留 | 理由 |
|---|---|
| 中断/异常入口 + IDT/GDT | 硬件必需 |
| 物理/虚拟内存管理（含页表、堆） | 一切的基础 |
| 线程/进程与调度（含 SMP 后多核） | 隔离与并行的基础 |
| 系统调用门（唯一的用户态入口） | 权限边界 |
| 时钟/定时器 | 调度与超时 |
| 驱动加载器（PE 加载 + IRP 兼容层）+ PCI 枚举 | 硬件访问必须在内核侧 |

### C.3 从内核拆出去的清单（按优先级）

| 优先级 | 模块 | 现状 | 拆法 |
|---|---|---|---|
| P0 | 界面合成 `dwm.exe` | ✅ 已拆 | 已稳定，不再动 |
| P0 | 命令提示符 `cmd.exe` | 🟡 内核内 `console.c` | 保留内核侧最小终端驱动（字符收发），业务逻辑搬 `cmd.exe` |
| P1 | 文件管理器 / 资源管理器 | 🟡 内核内 `ui.c` | 独立 `explorer.exe`，通过系统调用访问 `fs` 服务 |
| P1 | 控制面板 / 显示设置 | 🟡 内核内 `dispset.c` | 独立 `control.exe` |
| P1 | 任务管理器 | 🟡 | 代码在 `tm2.c` 内联编译，未独立成 exe；后续独立 `taskmgr.exe`（读内核导出的统计） |
| P2 | SMB / SSH / RDP 客户端 | 🟡 部分在内核 | 全部搬用户态，走 socket，内核只留 TCP/IP |
| P2 | 注册表 | 🟡 `reg.c` | 独立 `regsvc.exe`（键值存储服务），内核只留句柄转发 |
| P2 | 记事本（🟡 基础版）/ 计算器（🟡 基础版）/ 图片查看 | ⬜ | 天然用户态 |
| P3 | 打印、字体管理、输入法 | ⬜ | 用户态服务 |
| P3 | 驱动加载器 | 🟡 | **留内核**（涉及 ring0 与 IRP），但驱动自身可跑 ring0 沙箱 |

### C.4 稳定性设计（服务于"减少内核崩溃"）

1. **崩溃隔离**：用户态进程异常 → 杀进程 + 弹"程序已停止工作" + 任务栏图标消失，内核不受影响。
2. **系统调用参数校验**：所有用户指针必须落在用户地址范围，长度做上限检查（防越界写内核）。
3. **内核 panic 最小转储**：记录 EIP/CR2/栈回溯到 `c:\system\logs\panic.log`，不整机死锁，尽力回桌面。
4. **服务守护**：`dwm.exe`、`cmd.exe` 等重要进程由内核侧看门狗重启（连续崩 3 次则降级到安全模式桌面）。
5. **回归门禁**：每轮构建必须通过冒烟脚本（登录→开 3 个窗→拖动→关闭→关机），任一失败不得交付。

---

