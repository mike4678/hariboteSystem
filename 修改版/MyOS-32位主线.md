# MyOS 32 位主线（haribote + dwm · Alpha 1.79 当前）

> 源码 `E:\OSDev\myos\haribote`、`E:\OSDev\myos\dwm`，工具链 `E:\OSDev\z_tools`，交付 `E:\OSDev\OSBuild`。本文件只放 32 位线的版本记录、架构、缺陷与规划；共用硬限制、需求台账见 `MyOS-共用约束.md`。

### 32 位线的 ⑦⑧ 新硬限制：现状与待办（2026-12-23 登记，正文口径见共用约束 33~52 行）

**本轮实际改动（可复核）**：`tools\mkdisk.py` 的 `DIR_FILES` 把 `("NOTE.EXE", "note/note.exe")` 换成 `("NOTEPAD.EXE", "note/note.exe")`（`note.c` 的构建产物仍叫 `note.exe`，只有盘上用户可见名要同名）→ `python ..\tools\mkdisk.py --vhd` 重生成 → 直接扫镜像 FAT 目录项验字节：`"NOTEPAD EXE"` 命中、`"NOTE    EXE"` 不再存在 → `tools\smoke.ps1` 启动回归：SMP 4 核全上线、`CD: atapi ch=1 drv=0 blocks=98344`、`ISO: mounted vol=MYOS_2026 joliet=1`、`DWM: compositor online`、串口无 `EXC`；镜像 201,326,592B / SHA256 `F01E3C5A…`，已归集 `E:\OSDev\OSBuild\myos.img` + `myos.vhd`。内核未重编（570,988B / 1,116 sectors），所以版本号仍是 Alpha 1.79。

**⑦ 文件名与 Windows 同名 —— 已合规 5 项（本轮补 `NOTEPAD.EXE`），差 2 项拆分 + 3 项未落地**

> ⚠️ 一个容易漏的前提：`tools\mkdisk.py` **只写 8.3 目录项，整个卷没有一条 LFN 记录**（全文搜 `0x0F` 只有 FAT 表项）。所以现在文件管理器里看到的全是短名（`CALC.EXE`、`NOTEPAD.EXE`、`SYSTEMK~1.EXE`）。按 ⑦ 第 ④ 条「用户可见一律长名」，**32 位 ⑦ 的显示层前置是 FAT32 LFN（写入 + 读取两侧）**；进程 cmdline 与任务管理器那一侧不依赖 LFN，可以先行。注意 `NOTEPAD.EXE` 本身是合法 8.3（7+3），不受 LFN 影响；受影响的是内核 `SystemKernel.exe`（8+3=11 字符名超长，只能落 `SYSTEMK~1.EXE`）这种。

| 组件 | 目标名 | 32 位现状 | 待办 |
|---|---|---|---|
| 内核 | `SystemKernel.exe` | ✅ 进程 cmdline `bootpack.c:5719`；镜像根目录 `SYSTEMK~1.EXE`（`mkdisk.py:274` 只写 8.3 项，卷上暂无 LFN） | 进程名合规；**文件管理器里会显示成 `SYSTEMK~1.EXE`**，用户可见名要等 FAT32 LFN |
| 合成器 | `dwm.exe` | ✅ `dwm.c:1113` cmdline；镜像 `SYSTEM\DWM.EXE` | 无 |
| 命令提示符 | 标题「命令提示符」+ `cmd.exe` | ✅ `bootpack.c:7433` = `c:\system\cmd.exe`，标题已改（8.6.1 四处） | 无 |
| 计算器 | `calc.exe` | ✅ 镜像 `USERFOLDER\ADMIN\DESKTOP\CALC.EXE` | 命名无；「无标题栏 + 算错」是独立缺陷 |
| 记事本 | `notepad.exe` | ✅ **本轮已改**：盘上目录项从 `NOTE.EXE` 改成 `NOTEPAD.EXE`（合法 8.3，7 字符名 + 3 字符扩展，不需要 `~1` 截断），`mkdisk.py` 的 `DIR_FILES` 只留一条、不并存旧名 | 命名已合规；内核内那个记事本窗口（`note.c` 的 `ui_open_note`）仍是内置实现，等拆进程时统一到同一映像 |
| 任务管理器 | `taskmgr.exe` | ⚠️ 名已定（#59 目标），但仍是核内 `tm2.c` 窗口，**无映像、无进程** | 拆成用户态独立程序：内核只留「采数 + 开窗接口」，`taskmgr.exe` 自己画（清单页/进程页/CPU 页），进程表里 cmdline 就是 `taskmgr.exe` |
| 文件管理器/桌面 | `explorer.exe` | ⛔ 桌面在 `bootpack.c`、文件管理器在 `ui.c`（`ui.c:161` 用标题当 cmdline） | 拆 `explorer.exe`：一个映像两种模式（无参=桌面，带路径=文件管理器窗口），原 `ui.c` 逻辑搬进去，内核留 `fs_open/readdir` 这类系统调用 |
| 控制面板/注册表/设备管理 | `control.exe` / `regedit.exe` / `devmgmt.msc` | ⛔ 未落地 | 随各自功能落地时按表命名，别先造名 |
| 样例程序 | 保持原名 | `hello.exe`/`star1.exe`/`gview.exe`/`tview.exe`/`mmlplay.exe` 等 | 无（按 ⑦ 第 ⑤ 条豁免） |

**⑧ 盘符可变更 —— 0 起步**

- 现状：`C:` 系统盘在 `bootpack.c` 里写死；光驱盘符硬编码 `E:`（1.79 落地时的实现）；**没有盘符表、没有图形入口、没有命令入口、没有持久化**，枚举顺序一变盘符就跟着变。
- 待办（按依赖顺序）：① 抽「卷表」结构（卷标识 / 当前盘符 / 类型 / 可移除标记），把 `C:` 与光驱的硬编码改成查表；② 卷标识取「分区 GUID → 卷序列号 → 设备路径+分区号」的退化链，保证改盘符后重启仍绑同一卷；③ 命令入口 `drives` / `setdrive C: D:`（控制台里先做，成本最低）；④ 图形入口：我的电脑/文件管理器对卷右键「更改驱动器号和路径」，系统盘置灰；⑤ 持久化 `c:\system\config\drives.ini`（与 64 位共用格式）；⑥ 可移除介质：拔盘保留映射、重新插回按卷标识复位，换盘走介质代次重新绑定（1.79 的介质代次已有，直接复用）。


### 32 位线 Alpha 1.79 进展与阻塞项（2026-12-23 本轮：光驱验收六条闭环 + 光盘 exe 运行）

**一句话**：把 1.78 留的验收口径全部点通——光盘以 **E: 盘符**进「我的电脑/文件管理器」、Joliet 中文长文件名、**光盘里的 PE32 exe 双击直接跑**、未放盘提示"请插入光盘"、**弹出 + 重新装盘后自动重挂**、光盘→C: 跨卷复制；过程中挖出两个真 bug：① 换盘后 `REQUEST SENSE` 因 ERR 已置位从不发出去，设备卡在错误态，每次 TUR 都失败（UA 永不清除）；② 登录期旧窗口按 sheet 索引复用误杀新窗口（控制台"开了但看不见"），根因是 `cons_stack` / `fifo.buf` 被重复释放把内存表打烂。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 光驱接盘符（`ui.c`） | 已完成 | 我的电脑驱动器栏出现 `E:CD-ROM`；点它 → 标题「我的电脑 - E: CD-ROM」、地址栏 `E:\`、右栏列出根目录 4 项；状态栏 `CD-ROM E:\ no disc - insert a disc` 只在无盘时出现 |
| Joliet 中文长文件名（`u2g.c` + `iso.c`） | 已完成 | `ISO: mounted vol=MYOS_2026 blocks=98344 root=27 joliet=1`、`U2G: table entries=21052`；列出 `安装说明.txt 141`、`驱动 <DIR> 2048`、`MYOS.IMG 201326592`、`HELLO.EXE 1024` |
| 光盘 exe 双击运行 | 已完成 | 双击 `HELLO.EXE` → 新控制台标题 `E:\HELLO.EXE`，输出 `Hello from HELLO.EXE - a PE32 image loaded by MyOS 2.0! working: ......... ok, exit through API 4.`，窗口留存（cmd /k 行为） |
| 未放盘提示 | 已完成 | `-EmptyTray` 启动 → `CD: atapi ch=1 drv=0 no disc`；点 E: 右栏「请插入光盘 / Please insert a disc into the drive and press F5 to read it」，EXC=0，不卡死 |
| 弹出（`cdeject`） | 已完成 | 控制台 `cdeject` → `Tray opened, the volume is unmounted.`；再点 E: → 请插入光盘，EXC=0 |
| 换盘 / 介质代次 | 已完成（真 bug 修复） | 外部 eject 后点 E: → `k=2 asc=0x3A`（NOT READY / 无盘）；外部 change 装盘后点 E: → `k=6 asc=0x28`（UNIT ATTENTION / 换盘）→ 三连重试吃掉 UA → `ISO: mounted ... joliet=1`，列表恢复，EXC=0 |
| 跨卷复制（光盘→C:） | 已完成 | 选中 `安装说明.txt` →「编辑→复制」→ 切 C: →「编辑→粘贴」→ 状态栏 `Copied 安装说明.txt`；C: 对象数 28→29，**重启后仍在**（`安装说明.TXT 141`）；FAT32 侧只落 8.3 短名 |
| 窗口回收回归（真 bug） | 已完成 | 修前控制台"进程在跑但窗口不可见"，串口 `CAPP: am=1920298835`（appmode 被踩成 `'s_pr'`）；修后连开 3 次控制台正常，`CTASK in appmode=0`、无 `CAPP` |
| 无光驱通道误判（健壮性） | 已完成 | `IDENTIFY PACKET DEVICE` 增加数据校验（`w0` / 非零字数 / 可打印型号字符），浮动通道不再被当成设备 |
| 调试串清理 + 版本号 | 已完成 | 清掉 `FMEXEC/ISOOPEN/VISO/CLK/FMROW/FMOPEN/ISOIN/GCS/DA7/DP/HID/DL/CTASK/CA1/CA2/CAPP/STP/ISOLD/ISORD/MCHK/PKT` 等临时串，仅保留启动期 `CD:` / `ISO:` 枚举日志；about / 任务栏 / 水印 / ui2 版本号统一 `Alpha 1.79` |
| 回归基线 | 已完成 | `-smp 1`、`-smp 4` 挂盘、`-EmptyTray` 三组：`LOGON OK`、`login True`、`DB:END`、串口无 `EXC`；`SystemKernel.exe` **564,476B**（≈1103 扇区，上限 1148） |

**两个真 bug 的根因（写进禁区，别再踩）**

- **换盘失败的根因不在 ATAPI 命令，而在 sense 通道**：`at_packet()` 出错后调 `at_sense()`，而 `at_sense()` 用 `at_wait(AT_DRQ,...)` 等"发 CDB 前的 DRQ"。此时设备状态是 `DRDY|ERR=0x41`，`at_wait` 见 ERR 立即返回失败 → **CDB 从来没发出去** → 设备停在错误态；QEMU 的 `media_changed` 只在**收到 `REQUEST SENSE` 时**清除，于是每次 TUR 都回 `CHECK CONDITION`，看起来"盘装回去了还是没盘"。修法：`at_sense()` 先重发 `PACKET(0xA0)`（写命令寄存器会清 ERR）再发 sense CDB，并补上 `LBA1=18` 的字节数上限（原来写 0）；TUR 加三连重试吃掉 `UNIT ATTENTION`。
- **"窗口开了但看不见"的根因是双重释放**：`close_constask()` 释放 `task->cons_stack`（64KB）与 `fifo.buf` 后不清零，主循环 `close_guiwin()` 又释放一次，memman 空闲表被插进重复块；随后新控制台的栈顶参数被别人的写覆盖成 `0x72705F33`（`'s_pr'`），`console_task` 走 appmode≠0 分支自关。修法：新增 `task_cons_res_free(task)` 幂等释放并清零所有字段，两处关闭路径都只调它；`close_guiwin()` 加 `sht->flags & 0x800` 关闭待决守卫，`gui_close_self()` 置位；顺带把 `open_constask_cmd()` 的 appmode 由 1 改 0，让"双击 exe"开出来的窗口像 `cmd /k` 一样留存。

**本轮遗留（下一步）**

- **SATA/AHCI 上的 ATAPI 枚举**未做：当前只有 legacy IDE PIO 双通道（`0x1F0`/`0x170`）。真机若只有 AHCI 控制器，光驱不会出现——属硬限制⑥的验收项，前置是 AHCI 控制器初始化 + 在该路径上跑 `IDENTIFY PACKET DEVICE` 与 PACKET 命令族。
- **与 U 盘（USB MSC）共用块设备/文件系统接口**未做：`iso.c` 直接吃 `atapi_read()`、`f32_*` 直接吃 ATA，尚未抽到统一 `blkdev` 层；U 盘 MSC 也只到枚举。
- **FAT32 长文件名（LFN）**未做：光盘→C: 复制后名字退化为 8.3（`安装说明.TXT`），内容与长度正确。
- **El Torito 安装盘自识别**、多次连续换盘 / 换不同容量盘的组合测试未做（本轮只验"弹出→装回同一张盘"）。
- 老格式 exe（`89 FF FF FF` 的 hrb）不再被 `cmd_exe` 支持：桌面 `HELLO3/4/5.EXE` 双击报 `Not a valid PE32 image (error -1)`，属历史遗留，非本轮引入。
- 1.77/1.78 遗留不变：ring3 真任务模型、PAE、AVX/XSAVE、IOAPIC 派发、48 核偶发 `GPF task=dwm`、任务管理器打开数秒 QEMU 退出。

> 本轮截图（`E:\OSDev\myos\shots\`）：`a179final1-exe.png`（E:\HELLO.EXE 运行）、`a179final2-back.png`（弹出 + 装盘后列表恢复）、`a179copy4-tail.png`（C: 末尾 `安装说明.TXT 141`）、`a179empty-click.png`（无盘提示）、`a179smp1-e.png`（单核浏览光盘）、`a179swapA-list2.png`（换盘后重挂）。

### 32 位线 Alpha 1.78 进展与阻塞项（2026-12-23 本轮：多核任意核数 + 光驱 ATAPI/ISO9660）

**一句话**：内核里两处"静态上限"被拆掉——① 每核表原来写死 `32` 套数组，扩容会撞内核镜像上限，改成**全部从内核高端堆按 4KB 动态分配**，核数变成运行时量，实测一路跑到 **64 核**；② 光驱从"BIOS 阶段能启动"变成"进系统还能读"——新增 **ATAPI PIO 驱动** + **ISO9660 只读层** + 开始菜单**「光盘」浏览窗口**，启动日志里能读到安装盘根目录和 `README.TXT` 的真实正文。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 每核表动态化（`smp.c`） | 已完成 | `smp_cpu`/`smp_tss`/`smp_runq`（指向 `[SMP_MAX_THREADS]` 的指针）/`smp_runq_head`/`smp_runq_len`/`smp_runq_lock`/`smp_bkl_efl`/`smp_bkl_last_cls` 全部改指针 + `smp_cap`；新增 `smp_zalloc()`（优先 `memman_alloc_high_4k`，按 4K 向上取整并清零）与 `smp_alloc_cpu(man,n)`；`SMP_MAX_CPU=256` 只作 sanity 上限 |
| MADT 早期扫描兼容 | 已完成 | 扫描发生在 memman 可用之前，先用静态临时表 `smp_apid[256]`/`smp_apfl[256]` 落 APIC id，`smp_this_cpu()` 在 `smp_cpu==0` 时回落到临时表；分配失败打 `SMP: no per-cpu memory` + `D_VER=0xdead0002` |
| 任务/统计表跟着动态 | 已完成 | `mtask.c` 的 `TASK_MAX_CPU` 换成运行时 `task_max_cpu`（`task_init()` 取 `smp_max_cpu()` 并夹在 1..256），`taskctl->cpu` 按此分配；`cpustat.c` 的 `CS_NCPU` 32→256，`struct CSTATE` 仍落在固定页 `0xB000`，实测结束于 `0xEEDC`（< `smp_trampoline_reserve()` 钉住的 `0xF000`） |
| 任意核数实测 | 已完成 | `-smp 4/8/16/32/48/64` 六组全进桌面：`SMP: per-cpu tables=0x00000004/0x08/0x10/0x20/0x30/0x40` + `SMP: online==…` 同值 + `LOGON OK`；64 核 `DB:END`、水印 `Alpha 1.78`；48 核首次出现过一次 `GPF task=dwm`，同配置重跑即正常（见遗留） |
| ATAPI 驱动（新增 `atapi.c`） | 已完成 | 双通道（`0x1F0`/`0x170`）× 双盘（master/slave）探测；判据**不靠** CHS 签名（QEMU 未发命令前 `LBA1/LBA2` 读回全 0，会把 CD 判成 ATA），改用 `IDENTIFY PACKET DEVICE(0xA1)` 能否返回 DRQ 数据；命令集 `PACKET(0xA0)`/`REQUEST SENSE(0x03)`/`READ CAPACITY(0x25)`/`READ(10)(0x28)`/`START STOP UNIT(0x1B)`；日志 `CD: atapi ch=1 drv=0 blocks=98344`、`ISO: drive=QEMU DVD-ROM` |
| ISO9660 只读层（新增 `iso.c`） | 已完成 | `iso_mount()` 读 LBA16 校验 `CD001`、取卷标/总块数/根目录 extent；`iso_resolve/list/read` 支持逐段走目录（`\` 与 `/` 都认）、名字去 `;1` 与尾点、读到文件尾；启动日志 `ISO: mounted vol=MYOS_2026 blocks=98344 root=24`、`ISO: root entries=2`、`ISO: head of README.TXT = MyOS 2026 install disc…` |
| 光盘浏览窗口（新增 `cdrom.c`） | 已完成 | 开始菜单新增「光盘」项（`SM_A_CDROM`）；窗口左侧目录列表（点目录下钻、点 `..` 回上级、↑/↓ 选择），右侧正文预览（走 `iso_read`，非可打印字符转 `.`），顶部显示型号/卷标/容量/当前路径，底部状态栏文件名+字节数；截图实测 `QEMU DVD-ROM  MYOS_2026  /`、`README.TXT 429` 与正文渲染 |
| 控制台命令 | 已完成 | `cdrom`/`cdinfo`（盘型、卷标、扇区数与 MB、挂载状态）、`isols [path]`（列目录）、`isocat <path>`（读文本文件） |
| 安装盘根目录修复（`tools\mkiso.py`） | 已完成（真 bug） | 原 `dirrec()` 把记录总长固定写 34、名字长度写到第 33 字节（规范是第 32 字节），导致**任何读目录的规范实现都只能列出第一条（父目录项）**；改为 `total = 33 + len(name)` 补齐偶数字节、`r[32] = len(name)`。现在根目录 4 条：`self`/`parent`/`README.TXT;1`@LBA25/`MYOS.IMG;1`@LBA40，并把安装说明真写进 LBA25 |
| `iso_read` 短缓冲越界 | 已完成（真 bug） | 原实现把调用方缓冲当 2048B 扇区缓冲用——把 429B 的文件读进 64B 栈缓冲会打烂栈（现象：`PF cr2=0x4d00bed6 not-present/write` 后连锁 `EXC #14 eip=0x5c`，DWM 起不来、`NO LOGIN`）；改为读进内部 scratch 再按需拷贝，修后同一测例 `LOGON OK` + `DWM: compositor online` |
| 镜像空间 | 已完成（放宽上限） | 引导把内核从扇区流式读到 `0x10000`，原守卫 1140 扇区；1148 扇区终点 `0x9F800` 仍在 EBDA `0x9FC00` 之下，故把人守改 1148。当前 `SystemKernel.exe` **583,944B / 1141 sectors**（余量 7 扇区）；`cdrom.c` 的目录数组与预览缓冲改**运行时从内核堆分配**（静态数组会直接进镜像，多出约 10KB） |
| 回归基线 | 已完成 | `-smp 1`、`-smp 4` 挂光盘带网卡、`-smp 32` 三组：`LOGON OK`、`login True`、`DB:END`、水印 `Alpha 1.78`、串口无 `EXC`；`PG: dir=0x0fff7000`、`PGAS: iso=1` 保持 |

**为什么这样切（设计取舍）**

- **必须动态化，不能"把 32 改大"**：per-CPU 数组全在 `.data/.bss` 里，32→256 大约多 20KB~30KB，而内核镜像只剩个位数扇区余量，静态扩容直接撞死；改成堆分配后，核数只跟内存有关，`SMP_MAX_CPU=256` 退化成"防越界的上限"。
- **临时表 + 运行时表两段式**：MADT 扫描必须早于堆可用，所以先用 256 项静态临时表存 APIC id，`smp_init()` 里再一次性分配真表并回填——这样没引入新的启动顺序依赖。
- **ATAPI 判据用 `0xA1` 而不是寄存器签名**：QEMU 的 IDE 模型在未发命令前不填 `LBA1=0x14/LBA2=0xEB`，按签名判会把光驱错判成硬盘；`IDENTIFY PACKET DEVICE` 能返回 DRQ 数据才是硬证据，这条已在代码注释里写明，避免以后被人"优化"回去。
- **光盘窗口的缓冲走堆**：`struct ISOENT[32]` + 2KB 预览缓冲若做静态，镜像要多背约 10KB（等于 20 个扇区），改成打开窗口时 `memman_alloc_4k`、关窗归还，镜像大小回到可控范围。

**本轮遗留（下一步，按依赖顺序）**

- **Joliet / Rock Ridge 未做**：当前只按主卷（PVD）的 8.3 名字解析，长文件名与 Unicode 名会退化成 `README.TXT` 这种短名；中文文件名光盘暂时读不出正确名字（内容不受影响）。
- **光驱还没进「我的电脑 / 文件管理器」盘符列表**：本轮入口是开始菜单「光盘」+ 控制台三条命令；`我的电脑`（`disk_task`）是分区表视图（`part_*`），文件管理器（`fm_task`）走 FAT32（`f32_*`），把 ISO 接成独立盘符要先把"目录列举/打开/复制"抽成后端无关的接口，属下一轮的结构改动。
- **验收口径里还差的几项**：光盘里的 exe 双击运行、未放盘时的"请插入磁盘"提示、弹出/换盘（介质代次失效）、El Torito 自识别"自己就是从这张盘启动的"、SATA/AHCI 上的 ATAPI、U 盘 MSC 与光驱共用块设备接口——均未做。
- **48 核偶发 `GPF task=dwm`**：一次 48 核启动在 `DWM: compositor online` 之后报 `GPF task=dwm sel=0x28 err=0x28 eip=0x9793` → `dwm.exe exited`，同配置重跑正常，暂判高核数下的偶发竞争，未定位。
- 1.77 遗留不变：私有页目录还没接到 ring3 应用（需先开 `CR4.PGE` + 给 64MB 以下的 4KB 内核页打 G 位，4MB 页 bit8 是 PAT 不能置 G）、ring3 真任务模型、PAE、AVX/XSAVE、IOAPIC 派发、真机验收。

### 32 位线 Alpha 1.77 进展与阻塞项（2026-12-23 本轮：每任务地址空间内核设施 + 隔离自测）

**一句话**：分页从"一份全局页目录"推进到"每任务可选私有页目录"——`pg_as_new()` 复制内核目录得到一份私有 PD，用户窗口 `0x20000000`–`0x203FFFFF` 在该目录里由任务自己建 4KB 映射；**换地址空间不需要一行切换代码**，因为硬件任务切换本来就会从 TSS 偏移 `0x1C` 装载 CR3。自测用**同一个虚拟地址**在两个私有目录里映射两块不同物理页，写读互不可见（`iso=1`），内核目录里该地址仍是 not-present。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 私有页目录 `pg_as_new()` | 已完成 | 从最高空闲块取 4KB 做 PD，复制内核目录 1024 个 PDE（内核代码/栈/堆/MMIO 全部照旧可用），再把用户窗口那一个 PDE 清零；实测 `pgA=0x0FFEC000`、`pgB=0x0FFEB000` |
| 每任务用户窗口 `0x20000000`–`0x203FFFFF` | 已完成 | 选在"RAM 之上（`ram_top=0x10000000`）、PCI hole 之下"的空白段，内核身份映射里本来就是 not-present，所以私有映射不与任何内核/应用内存冲突；每任务一套 4KB 页，互不共享 |
| `pg_as_map4k/unmap4k/probe` | 已完成 | 私有页表按需建在**该目录**里（不动内核页表），`pg_as_probe(pd,va)` 可软件遍历任意目录（不触发 `#PF`，测试用） |
| `pg_as_free` | 已完成 | 归还窗口页表 + PD 本体并把目录从表里摘掉（AS 上限 32） |
| `task_set_pd(task, pd)` | 已完成 | 只写 `t->tss.cr3`；硬件任务切换即换 CR3，`task_switch_cpu`/`farjmp` 路径零改动 |
| 隔离自测 `pg_as_selftest()` | 已完成 | `PGAS: a=0xa5a55a5a b=0x5a5aa5a5`（同 VA 读回两个不同值）、`pa1=0xa5a55a5a pa2=0x5a5aa5a5`（物理页各归各）、`kernel=0x00000000`（内核目录看不到窗口）、`probeA/probeB` 分别指向两块物理页、**`iso=1`** |
| 诊断槽 88~95 | 已完成 | 88 AS 数量、89 iso 结果、90 窗口 VA、91/92 两个目录读回值、93 切目录次数、94 私有页表分配失败数、95 `#PF` 总数 |
| 回归基线（1.76 全部保留） | 已完成 | 4 核带网卡 / 单核带网卡：`LOGON OK` + `DB:BEGIN`/`DB:END` + 水印 `Alpha 1.77` + 32 图标 + 任务栏；`PG: on=1 cr3=0x0ffff000`，四核 `CR0=80010033 CR3=0ffff000 CR4=610`；`#PF` 0、串口无 `EXC`（内核任务仍用内核目录，行为未变） |
| 交付件 | 已完成 | `SystemKernel.exe` **566,708B / 1,107 sectors**（上限 1,140）；`pg.c` 347 → **618 行** |

**为什么这样切（设计取舍）**

- **不做 higher-half 内核**：现有内核按物理地址直接访问 RAM（`0x00400000` 起的高端堆、`0xA000` 诊断页、`0x0FE4/0x0FE8/0x0FEC` 全局槽），改成"内核搬去 3G 以上"要重写全部指针与驱动，与本轮"稳定性第一"冲突。所以私有目录 = **内核目录的完整副本 + 只覆盖一个空白窗口**，既拿到隔离能力，又让所有现存代码零改动。
- **窗口放在 `0x20000000` 而不是低地址**：低 64MB 是 4KB 映射的内核区，改任何一页都可能伤到内核；`0x20000000` 之上原本 not-present，唯一代价是私有页表要按需新建（已由 `pg_as_pt()` 处理）。
- **靠硬件 TSS 换 CR3**：1.76 修 `TSS.cr3` 三重故障时顺手确认了"far jmp 会装载 TSS 里的 CR3"，因此每任务地址空间**不需要自己写切换汇编**，只写 `tss.cr3` 即可——本轮直接把这一点做成了 API。

**本轮遗留（下一步，按依赖顺序）**

- 私有目录目前**只有自测在用**：ring3 应用任务还没挂上自己的 PD。接过去之前必须先开 `CR4.PGE` 并给 64MB 以下的 4KB 内核页打 G 位（4MB 页的 bit8 是 PAT，**不能**置 G），否则每次任务切换换 CR3 都会整表刷 TLB，GUI 会明显变卡。
- 真正 ring3 任务模型（用户态任务 + 每进程窗口 + 内核 copyin/out + 窗口权限位 US 校验）仍是主线下一步；`pg_map_user`/`pg_as_map4k` 已具备调用条件。
- PAE（>4GB 物理）、AVX/XSAVE、IOAPIC 中断派发、真机验收未做；1.75 四条遗留（`task_smp_test` 自测后停摆、业务任务未走 `task_run_cpu`、同任务多应用共用 x87、BSP CPU% 恒 100%）不变。

### 32 位线 Alpha 1.76 进展与阻塞项（2026-12-23 本轮：分页底座 + TSS.cr3 三重故障 + 网卡守护任务饥饿）

**一句话**：内核从"无分页平坦段模型"切成 **identity map（虚拟=物理）** 分页模型——4 个 CPU 全部 `CR0=0x80010033`（PG+WP+ET）/ `CR3=0x0ffff000`，ring3 合成器与全部现有应用在分页下照常跑；本轮同时挖出并修掉**两个真 bug**：① 硬件任务切换从 TSS 偏移 `0x1C` 装载从未初始化过的 `cr3`，一分页就写坏 CR3 → `#PF` → `#DF` → **三重故障无限重启**；② 网卡守护任务在 level 2 常驻 `for(;;)` 把 level 9 内核任务**永久饿死**，造成"只要挂上可用 rtl8139 就登录不了"（1.75 起就存在，与分页无关）。4 核 / 单核 × 带网卡 / 不带网卡四种组合全部 `LOGON OK` + `DB:BEGIN/DB:END`（水印 `Alpha 1.76`）。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 新增 `pg.c`（347 行）分页底座 | 已完成 | `pg_init/pg_enable/pg_is_on/pg_kernel_cr3/pg_probe/pg_map_user/pg_unmap_4k/pg_restore_4k/pg_fault/pg_fault_count/pg_selftest`；串口 `PG: dir=0x0ffff000 pt=16 4k=64M 4m=1216M ram_top=0x10000000` / `PG: on=1 cr3=0x0ffff000 cr0=0x80010033` / `PG: probe 0=0 kern=0x280000 pdir=0xffff000 lapic=0xfee00000 heap4m=0x8000000` |
| 映射布局（见下表） | 已完成 | 64MB 以下 4KB 页（**PTE 带 user 位**，否则 ring3 访问自身段内存就 `#PF`）；64MB~`memtotal` 与 3G~4G 走 4MB PSE 页；3G~4G 用 `PWT|PCD` uncached，覆盖 LFB(`0xFD000000`)/LAPIC(`0xFEE00000`)/IOAPIC |
| 页表内存来源 | 已完成 | 新增 `memman_alloc_high_4k()`（`memory.c`）：从**最高**空闲块尾部切 4K 并向下对齐，避免吃掉低端 `0xA000` 诊断页与 `0x8000` 引导标记（与 1.75 `task_alloc_high` 同策略） |
| 开启分页的汇编原语 | 已完成 | `naskfunc.nas` 新增 `_load_cr2/_load_cr3/_store_cr3/_load_cr4/_store_cr4/_asm_paging_on`（MOV CR3 → CR4|=0x10(PSE) → CR0|=0x80010000(PG|WP)，`io_cli/sti` 包住） |
| AP 晚加入分页 | 已完成 | `struct SMPCPU` 加 `pg_on`；`smp_ap_idle()` 循环顶部检测"内核已开分页而本核未开"→ `asm_paging_on(pg_kernel_cr3())`；identity map 下 AP 晚进无一致性问题，实测 3 个 AP 全 `CR3=0x0ffff000` |
| #PF 可观测 | 已完成 | `exc.c` vector 14 读 CR2 + 解析 errc（not-present/protection、read/write、user/kernel）打印 `PF cr2=...`，并记 `pg_faults` 与诊断槽 85/86/87；本轮全程 `#PF` 计数 **0**、串口无 `PF cr2`、无 `EXC` |
| TSS.cr3 三重故障（真 bug） | 已完成 | 见"坑 1"：首个带分页镜像 18 秒内重启 23 次；修后单次启动到桌面 |
| 网卡守护任务饿死内核（真 bug） | 已完成 | 见"坑 2"：`net_start` 的守护任务原来 `task_run(task, 2, 1)`，改为 `task_run(task, MAX_TASKLEVELS - 1, 1)`（与内核任务同级轮转）；修后带 rtl8139 也能 `LOGON OK` |
| 回归基线 | 已完成 | 4 核带网卡 / 4 核无网卡 / 单核带网卡 / 单核无网卡：均 `LOGON OK` + `DB:BEGIN` + `DB:END`，`DWM: compositor online`，桌面 32 图标 + 任务栏 + 水印 `Alpha 1.76`；`info registers` 全核 `CR0=80010033 CR3=0ffff000 CR4=610` |

**分页映射布局（identity map，虚拟=物理）**

| 区间 | 粒度 | 属性 | 用途 / 说明 |
|---|---|---|---|
| `0x00000000`–`0x04000000`（64MB） | 4KB（16 个页表） | P/RW/**US** | 内核映像、`0xA000` 诊断页、低端堆、全部现有 ring3 段；**页 0 必须映射**——`0x0FE4/0x0FE8/0x0FEC` 三个全局槽在 C 代码里被当指针用（`*((int *)0x0FEC)` 遍布 `bootpack.c`/`console.c`），设为 not-present 会立刻炸 |
| `0x04000000`–`memtotal`（实测 `0x10000000`=256MB） | 4MB PSE | P/RW/US，cached | 高端堆、应用大段、页表自身（页表从最高块取，落在这一段） |
| `0xC0000000`–`0x100000000` | 4MB PSE | P/RW/PWT/PCD **uncached** | PCI hole、LFB、LAPIC、IOAPIC；避免显示模式切换移动 LFB 时 `#PF`/缓存不一致 |
| `memtotal`–`0xC0000000` | 未映射 | — | 越界访问立即 `#PF`，是后续"脏指针早暴露"的抓手 |

**本轮踩到的两个真坑**

1. **TSS.cr3 从未初始化 → 一分页就三重故障重启**：首版带分页镜像表现为"18 秒内 23 次引导"，串口 1,201 行。用 `-d int,cpu_reset` 抓到决定性证据：`check_exception old: 0x8 (DBLE) new 0xe (PAGE)` + `Triple fault`，寄存器快照 `CR3=2019120b`（非页对齐垃圾值）、`CR2=0026f870`（正好是 IDT 内 vector `0x0E` 的门项地址）。根因：**x86 硬件任务切换（far jmp 到 TSS 选择子）会从 TSS 偏移 `0x1C` 的 `cr3` 字段装载 CR3**，而 `struct TSS32` 的 `cr3` 以前从未被写过——分页关闭时无害，一分页就让每次任务切换把 CR3 写成 0/垃圾，取 `#PF` 门项时二次 `#PF` → `#DF` → 三重故障。修法三处：`task_init()` 逐槽 `tasks0[i].tss.cr3 = pg_kernel_cr3()`；`smp_tss_setup()` 写 `tss->cr3`（该函数早于 `pg_init` 跑，值为 0，故还需第三步）；新增 `task_set_cr3_all()` / `smp_tss_set_cr3_all()`，在 `pg_enable()` 打开分页成功后立刻把所有已建 TSS 的 `cr3` 补成真值。**不变量：任何 TSS 的 cr3 必须恒等于当前内核页目录物理地址。**
2. **网卡守护任务饿死内核任务 → 挂网卡就登录不了（1.75 起就有的老 bug）**：现象是"只要 `-device rtl8139` 可用，按键只在内核打印 `K:28 kw=...`，登录任务收不到任何消息（无 `LM:`、无 `LOGON OK`），画面停在只有 DWM 背景图标的半成品桌面，之后变灰"。用 1.75 / 1.76 各跑一遍 A/B 证明**与分页无关**。根因：`net_start()` 把守护任务放在 **level 2**，而 `net_task()` 是常驻 `for(;;){ net_service(); io_stihlt(); }`；`bootpack.c` 在 `net_start()` 之后才调 `ui_open_logon()`，内核任务在 **level 9**——一旦 level 2 有任务常驻，level 9 的内核任务就再也拿不到 CPU，登录窗虽然建出来（`gui_open` 内联完成），但主循环里的桌面构建（`g_logon_done && !g_desk_built` → `desk_after_login`）永远跑不到，任务栏/登录流程全断。修法：守护任务改到 `MAX_TASKLEVELS - 1`（与内核任务同级轮转，不再能吃满一级队列）。

**本轮遗留（下一步）**

- 当前只有**一份内核地址空间**：`pg_map_user()` / `pg_unmap_4k()` / `pg_restore_4k()` 已备好并有 `smp_invlpg` 跨核失效，但**还没有调用者**——每 TASK 独立地址空间、ring3 真任务模型（用户态任务 + 每进程页目录 + 内核映射共享）是下一步主线。
- PAE（>4GB 物理）、AVX/XSAVE、IOAPIC 中断派发、真机验收未做。
- 1.75 的四条遗留不变：`task_smp_test` 自测后整机数分钟内停摆（`#if TASK_SMP_SELFTEST` 关闭）、业务任务尚未实走 `task_run_cpu`、同一任务内多 ring3 应用共用一份 x87、BSP CPU% 恒 100%。

### 32 位线 Alpha 1.75 进展与阻塞项（2026-12-23 本轮：TASK 级 per-CPU 队列 + 跨核迁移）

**一句话**：调度器从"一张全局队列"改成"每 CPU 一张队列"，硬件 TSS 任务可以被其它核偷走并在新核上带着自己的 x87/SSE 现场继续跑，跑完能把核还回 `smp_ap_idle()`；4 核与单核都正常进桌面（水印 `Alpha 1.75`、DWM 合成器在线、`LOGON OK`）。本轮同时挖出并修掉一个**会伪装成"卡死在启动"**的真 bug：节拍定时器在"同一任务续跑"时没有重新装填，导致第一次任务轮转之后就再也没有任务切换。

| 项 | 状态 | 实测判据 |
|---|---|---|
| 每 CPU 运行队列（`struct TASKCPU`：`tid`/`now_lv`/`lv_change`/`switches`/`steals`/`level[10]`） | 已完成 | `TASKCTL` 只剩 `cpu` 指针 + `tasks0[1000]`；`task_now()` 返回**本核**正在跑的 TASK；`task_switch()` = `task_switch_cpu(task_local_cpu())` |
| 队列块内存位置 | 已完成（真 bug 修复） | 见下方"坑 1"：队列块 304KB 若由低端堆给出会在 `0x26000~0x70384` 压掉 `0xA000` 诊断页与 `0x8000` 引导标记；改为 `task_alloc_high()` 从**最高空闲块**取（实测 `TCTL ptr=0x4C0000`、`TCPU ptr=0x50B000`），低端堆原样保留给 UI 图层 |
| TASK 跨核派发 | 已完成 | 新增 `task_run_cpu(task,cpu,level,prio)`/`task_cpu_take(cpu)`/`task_switch_cpu(cpu)`/`task_steal_l()`/`task_take_l()`/`task_to_idle(cpu)`；`smp_ap_idle()` 先 `task_cpu_take(idx)`，拿到就 `asm_fpu_enable()+asm_fxrstor(tk->fpu)+farjmp`，队列空则 `task_steal_l()` 从别的核偷 `migratable` 任务 |
| AP 回 idle | 已完成 | AP 的 TR 已是 per-CPU TSS（1.72 起），`task_to_idle(cpu)` 直接 `farjmp(0, smp_cpu_tss_sel(cpu))`，精确回到 `smp_ap_idle()` 那次 farjmp 之后；新增 `smp_cpu_tss_sel/smp_cpu_set_task/smp_cpu_in_task` 访问器与 `SMPCPU.in_task` |
| FPU 现场随任务走 | 已完成 | `task_switch_cpu` 换出 `asm_fxsave`、换入 `task_fpu_restore_now()`；`task_smp_test` 里每个 worker 独立控制字 `0x037F+k*0x100` 跨核比对零失配（本轮实跑：3 worker 分别落到 CPU1/2/3，`W=`/`P=`/`I=` 全齐，`EFG` 之后正常进 `usb: no UHCI controller`） |
| 回归基线（1.74 全部复现） | 已完成 | 4 核：`NCPU=4`、`AP_ON=3`、`ONLINE=4`、`IPI=3`、`CALL_OK=3`、`CALL_SUM=0x17E80000`、`TASK_FPU=2 / 失配 0 / cw=0x033F,0x073F`、`TOP=1,4,1,4,4`、`JOB=8`；串口无 `EXC` 行；单核：`NCPU=1`、`TASK_FPU=2` |
| 节拍定时器重装填 | 已完成（真 bug 修复） | 见下方"坑 2" |

**本轮踩到的两个真坑**

1. **队列块压掉诊断页**：`struct TASKCTL`（1000 个 TASK × 304B ≈ 300KB）若走 `memman_alloc_4k`，首次适配会把它放在低端堆 `0x26000`，一直占到 `0x70384`——看起来没越界，但低端堆被吃掉 300KB 后，登录/桌面阶段的图层分配一路顶到 `0x9D2080`，写穿到 `0xA000` 的诊断页与 `0x8000` 的引导标记：症状是槽位内容像代码、0x809c 标记读回 0、DWM 掉回 legacy 渲染、登录窗只剩一个空"欢迎"框。试过 `static struct TASKCPU taskq[32]` 放 .bss → 内核 1355 sectors 直接撞 `mkdisk` 的 1140 sectors 上限，所以只能从堆里取，且必须从**高端**取。
2. **定时器不重装填 → 轮转一次之后永久停止**：`task_switch_cpu()` 里 `timer_settime(task_timer, new_task->priority)` 原来写在 `if (new_task != now_task) farjmp(...)` 分支里。只要"下一个还是自己"（例如内核任务独占 level 1），定时器就再也不装填，`inthandler20` 的 `ts` 永远为 0 → **此后再无任务切换**。表现极具迷惑性：串口停在 `DWM: wait t0` 六秒整（等待超时那一刻才因为内核主动让出而恢复），登录窗不画控件、`BOXFILL bad`、`DWM attach timeout`。修法：重装填提到比较之前，无条件执行。

**本轮遗留（下一步）**

- `task_smp_test()`（槽 54~63）本轮实跑验证过功能（3 个 worker 被 CPU1/2/3 抢走、迁移计数、FPU 控制字零失配），但**自测结束后整机会在几分钟内停摆**（清理 AP 队列、保留 worker 栈都试过，仍复现），因此当前以 `#if TASK_SMP_SELFTEST` 编译关闭，避免把不稳定带进正常启动。修好回收路径（worker 睡眠后栈/描述符的再引用判定）后再默认打开。
- 跨核迁移目前只对 `migratable=1` 的任务生效，正常启动路径还没有业务任务走 `task_run_cpu`（首批用户留给 ring3 任务模型）。
- 同一任务内多个 ring3 应用仍共用一份 x87 状态（`start_app` 借上下文模型所致）；BSP CPU% 恒 100%；大小核只有 CPUID 识别、无迁移冷却。

### 32 位线 Alpha 1.74 进展与阻塞项（2026-12-22 本轮：任务级 FPU 现场 + TS/#NM）

> 1.73 只给 SMP 内核线程加了现场；主线真正的调度单位是 `struct TASK`（硬件 TSS 切换），x87/SSE 仍是全核共用一份。本轮把现场挂到 TASK 上，并挖掉了硬件任务切换埋的 CR0.TS 坑。

#### 为什么必须做

- 主线所有窗口/应用都跑在 TASK 上下文里（ring3 应用由 `start_app()` 借当前任务进入），两个任务交替用浮点会互相污染：A 的控制字与中间值漏给 B，B 算完漏回 A，结果不可复现。
- ring3 用户程序（PE 里的浮点、编译器生成的 SSE）一旦上量，没有 per-task 现场就是随机错误。

#### 做法（`mtask.c` / `bootpack.h` / `exc.c` / 五个任务入口）

1. **TASK 加现场**：`struct TASK` 增 `fpu`/`fpu_raw`，每个任务 528 字节镜像（512B 现场 + 16B 对齐余量），用 `memman_alloc` 按需分配；任务槽退役时 `task_fpu_release()` 归还；`task_alloc()` 复用槽时重写默认态（`FCW=0x037F`、`MXCSR=0x1F80`）。
2. **两个切换点成对保存/恢复**：`task_switch()`（时间片抢占）与 `task_sleep()`（主动让出）在 `farjmp(0, sel)` 之前 `fxsave` 当前任务，返回之后调 `task_fpu_restore_now()`。
3. **`task_fpu_restore_now()`**：先 `asm_fpu_enable()`（清 TS/EM、保持 MP/NE 与 `CR4.OSFXSR`），再 `fxrstor` 本任务镜像。
4. **硬件任务切换会置 CR0.TS —— 本轮最大的坑**：`ljmp` 到 TSS 后 CPU 自动把 TS 置 1，新任务的第一条 x87/SSE 指令直接吃 `#NM`（实测串口 `EXC #7 eip=0x00000010 cs=0x00010216 cpl=3`，异常帧数值全乱，随后连环 `#0`/`#6`，整机停摆）。因此所有"新任务首次进入"的入口都必须先清 TS：`task_idle`、`console_task`、`dwm_task_main`、`net_task`、`netcheck_task`、两个自测任务，统一调 `task_fpu_restore_now()`。
5. **`#NM` 兜底**：`exc.c` 的 `exc_dispatch()` 对 vector 7 走惰性路径——清 TS、恢复当前任务镜像、返回 0 让桩 `IRETD` 重执行那条指令，不再当崩溃记录、也不再把任务踢出队列。这样任何遗漏的入口也不会炸机。

#### 验证（启动自测，约 1.2 秒）

`task_fpu_test()`：两个测试任务各持不同 x87 控制字（`0x037F` / `0x077F`），各自循环 40 次"读回控制字 → 比对 → `io_hlt()` 等被时间片抢占"，回报失配次数与末次控制字。

| 项 | 槽位 | `-smp 4` | `-smp 1` |
|---|---|---|---|
| TASK 自测 TASK_OK | 50 | **2** | **2** |
| 失配次数（A<<16 \| B） | 51 | 0 | 0 |
| 末次控制字 A / B | 52 / 53 | 0x033F / 0x073F | 0x033F / 0x073F |
| SMP 线程 FPU（1.73） | 46 / 47 / 48 | 2 / 0x033F / 0x073F | —（单核不跑） |

- 串口无 `EXC` 行（修 TS 之前每次都刷 `EXC #7`）。
- 1.73 的 SMP 数据全部复现：ONLINE=4、IPI/TLB/CALL=3、CALL_SUM=CALL_EXP=0x17E80000、SEQ_SUM=PAR_SUM、THR=3、JOB=8、PRIO/MIG/BAL=1/1/1。
- 登录屏 → 桌面正常，右下水印 `Alpha 1.74`。

#### 本轮踩坑（下一轮别重犯）

- **TS 必须先清**：硬件任务切换置 TS，新任务首条浮点指令必 `#NM`；`#NM` 的异常帧日志会显示 `eip=0x10`、CS 乱值，很容易被误判成"栈被踩坏"。
- **自测任务要与内核任务同级**：`task_fpu_test()` 在 `task_run(task_a, 1, 2)` 之前执行，此时内核任务还在 level 0；测试任务若投到 level 1 就永远得不到调度（本轮第一次跑就是 60 秒空转、槽位全 0）。
- **`mtask.c` 不能调 `smp.c` 的 `smp_logval()`**：它是 static，链接直接 `Warning : can't link _smp_logval`，自测结果改成只写诊断槽。

#### 遗留

- ring3 应用借当前任务上下文运行，**同一任务内的多个应用仍共用一份状态**（haribote 模型限制）；真正的进程级隔离要等 ring3 任务模型。
- AVX/XSAVE（256 位 YMM 与 `CR4.OSXSAVE`）、`#XF`（向量 19）专用 handler 未做。

### 32 位线 Alpha 1.73 进展与阻塞项（2026-12-22 本轮：FPU/SSE 现场保存）

> 本轮补上 ring3 任务调度的前置条件：**每条 SMP 内核线程拥有自己的 512 字节 FXSAVE 现场**，切换时按线程保存/恢复 x87 + SSE 状态。1.72 的 4 核全绿数据全部复现。

#### 为什么必须做

- 1.72 之前 SMP 线程只有整数寄存器现场（`smp_ctx_switch` 存 EBP/EBX/ESI/EDI 后换栈），x87/SSE 寄存器是**全核共用一份**。两条线程都用浮点时会互相踩：A 设的控制字与计算中间值漏给 B，B 算完又漏回 A，结果不可复现。
- 同时 `CR0.EM/TS` 从未清、`CR4.OSFXSR` 从未置位——内核根本没使能过 SSE，任何 SSE 指令都会落进 #UD/#NM。

#### 做法（`smp.c` + `naskfunc.nas` + `bootpack.h`）

1. **线程结构加现场指针**：`struct SMPTHREAD` 增 `unsigned int fpu`，指向 512 字节 FXSAVE 镜像；镜像取自静态池 `smp_fpu_pool[SMP_MAX_THREADS][528]`（每槽多留 16 字节以做到 16 字节对齐——`fxsave/fxrstor` 对未对齐地址会 #GP）。
2. **新线程的镜像是"合法默认态"而不是全零**：`smp_fpu_area_init()` 先清零，再写 `FCW=0x037F`（全掩码）、`MXCSR=0x00001F80`；全零 MXCSR 会把所有 SSE 异常打开，第一条 SSE 指令就炸。
3. **切换点补保存/恢复**（4 处切换点改 3 处）：
   - `smp_ap_idle()` 派发线程前 `asm_fxrstor(t->fpu)`；
   - `smp_timer_tick()` 抢占前 `asm_fxsave(t->fpu)`；
   - 新增 `smp_thread_yield()`（协作让出：`fxsave` → `state=1` → 切回 idle，idle 重新入队并在派发前 `fxrstor`）。
   - `smp_thread_exit()` 不需要保存：栈与镜像随 `used=0` 一起回收。
4. **每核使能 FPU/SSE**：新增汇编 `asm_fpu_enable()`（BSP 在 `smp_init` 开头、AP 在 `smp_ap_enter` 载入 GDT/IDT 之后各调一次）：清 `CR0.EM(2)/TS(3)`、置 `CR0.MP(1)/NE(5)`、置 `CR4.OSFXSR(9)/OSXMMEXCPT(10)`，再 `fninit`。
5. **老 nask 不认新指令，全部用 DB 字节发**：`fxsave [eax]=0F AE 00`、`fxrstor [eax]=0F AE 08`、`fnstcw [esp]=D9 3C 24`、`fldcw [esp]=D9 2C 24`、`mov eax,cr0/cr4=0F 20 C0 / 0F 20 E0`、`mov cr0/cr4,eax=0F 22 C0 / 0F 22 E0`、`fninit=DB E3`（沿用 1.65 用 `DB 0x0f,0xa2` 发 CPUID 的老办法）。

#### 验证：正向 + 负对照（本轮最关键的一步）

- **自测 `smp_fpu_test()`**：在另一个 AP 上起两条线程，各自把自己的 x87 控制字设成不同值（`0x037F` / `0x077F`），循环 1200 次"读回控制字 → 比对 → `smp_thread_yield()` 主动让出"，回报 `(失配次数<<16) | 末次控制字`。
- **正向（带 fxrstor）**：`D_FPU_OK=2`、`D_FPU_A=0x0000033F`、`D_FPU_B=0x0000073F` —— 两条线程各 0 次失配，各自控制字原样回来（`0x037F&0x0F3F=0x033F`、`0x077F&0x0F3F=0x073F`）。
- **负对照（临时注释掉 idle 派发前的 `asm_fxrstor` 后重建）**：`D_FPU_OK=0`、A **336 次失配**、B **742 次失配**，两条线程末次控制字都塌成 `0x033F`（互相覆盖）。证明这套自测确实能抓到"没有现场保存"，不是空过。负对照做完立即恢复源码并重新构建，交付版是带 `fxrstor` 的。

#### 4 核回归（1.72 数据全部复现，`-smp 4`、`xp /128xw 0xa000`）

| 项 | 槽位 | 1.72 | 1.73 |
|---|---|---|---|
| NCPU / AP_ON / ONLINE | 3 / 13 / 14 | 4 / 3 / 4 | 4 / 3 / 4 |
| IPI_OK / TLB_OK / CALL_OK | 19 / 20 / 22 | 3 / 3 / 3 | 3 / 3 / 3 |
| CALL_SUM = CALL_EXP | 23 / 24 | 0x17E80000 | 0x17E80000 |
| SEQ_SUM = PAR_SUM | 25 / 26 | 0x07F80000 | 0x07F80000 |
| THR_OK / JOB_OK | 29 / 69 | 3 / 8 | 3 / 8 |
| CAL_TICR / CAL_HZ_M | 34 / 36 | 10,000,9xx / 1000 | 10,001,350 / 1000 |
| PRIO_OK / MIG_OK / BAL_MOVED | 114 / 117 / 121 | 1 / 1 / 1 | 1 / 1 / 1 |
| **FPU_OK / A / B** | 46 / 47 / 48 | —（未做） | **2 / 0x033F / 0x073F** |

- 登录屏与桌面正常，右下水印 `Alpha 1.73`；`-smp 1` 也能正常进桌面（单核时整个自测块不跑，FPU 槽保持 0，属既有行为，不是失败）。
- 版本串 `1.72 → 1.73`（`about.c` 1 处、`bootpack.c` 4 处、`ui2.c` 2 处），`SystemKernel.exe` **557,556B**、`myos.img` 192MB（kernel 1089 sectors @LBA4100）。

#### 本轮没做（下一层）

- **ring3 用户任务（`struct TASK`）还没有 per-task 现场**：本轮只覆盖 SMP 内核线程，32 位主线的用户任务切换仍共用一份 x87 状态。上 ring3 之前必须把 FXSAVE 镜像挂到 `TASK` 并接进 `farjmp`/`cmd_app` 路径。
- **AVX / XSAVE**：只做 FXSAVE（x87 + SSE）；256 位 YMM 需要 `xsave/xrstor` + `CR4.OSXSAVE`，留到后面。
- **#XF 专用 handler**：`OSXMMEXCPT` 已置位，但向量 19 还没有专门处理，SSE 异常目前落进通用异常分发。

### 32 位线 Alpha 1.72 进展与阻塞项（2026-12-22 本轮：4 核 SMP 复活 + LAPIC 标定）

> 本轮把 1.71 里 "4 核起不来，先退回 -smp 1" 的阻塞项彻底挖掉，并把任务管理器每核面板的绘制缺陷修好。结论：**4 核全绿、任务管理器常开 60 秒 QEMU 不退出**，`run.bat` 已恢复 `-smp 4`。

#### 1.70（补记：SMP 稳定性，与 TCG 断言根治）

1. **QEMU `record_save` 断言根因**：跳板代码在 `0x7000`，而参数块 `0x7EF0`、临时 GDT `0x7E00`、实模式栈 `0x7C00` 全在同一 4KB 页里，每唤醒一次 AP = 往已翻译代码页写数据，TCG 直接 abort。已搬离：参数块 `0x6EF0`、临时 GDT `0x6E00`、GDTR `0x6F30`、实模式栈 `0x6C00`；诊断槽从 `0x7100` 迁到独立固定页 `0xA000`（trace 页 `0xA800`）；`smp_trampoline_reserve()` 钉住 `0x1000~0xAFFF`，`cpustat` 块落地后扩到 `0xEFFF`。
2. **4 核只上线 2 核的根因（本轮最关键的发现）**：`smp_udelay()` 原来用 `RDTSC` 做微秒延时，而 **QEMU 的 qemu32 CPU 模型 RDTSC 是冻结的**（诊断槽 32/33 中间插 20 万次空循环，两值恒为 `127`）。于是 BSP 在第一个 `uid`（AP 未 ack 后的 50µs 等待）里永不返回，后续 SIPI 发不出去，表现为 `ONLINE=2`、所有 IPI/TLB/CALL/THR 槽为 0。
   - 修法：`smp_udelay()` 改为 **PIT channel 2 自由运行模式 2、divisor 65536（≈54.9ms 一个周期，除数已知 → 回绕无歧义）**，`smp_pit2_init/smp_pit2_read` 用 latch 命令 `0x80` 读 `0x42`，按 prev/cur 判断回绕累加，带 400 万次硬上限；`smp_wake_ap()` 在 INIT 后补 `smp_wake_deassert()`（写 `0x00008500` 满足 Intel 电平 INIT 顺序）。
3. **抢占后线程永远关中断跑**：抢占切换发生在 timer 中断门内（IF=0），切回 idle 上下文后 IF 仍是 0，于是**每次被抢占后重新派发的线程都在关中断状态下运行**（ticks 恒 0、永不交还 CPU）。修法：`smp_ap_idle()` 的 `smp_ctx_switch` 返回后补 `io_sti()`。修后优先级测试 PRIO_HI=9 / PRIO_LO=3、计数器 4.37M : 1.17M。
4. **已测死的三条延时死路**（别再踩）：(a) `RDTSC` 延时 —— qemu32 冻结；(b) PIT ch2 mode0 + `0x61` bit5 轮询 —— QEMU 不按 mode0 拉低该引脚，每次跑满 guard，慢约 10 倍，四核 bring-up 直接超时；(c) PIT ch0 latch 单通道 —— 除数未知 + `elapsed += x & 0xffff` 优先级坑，实测漂移 16/87/102/197/264/401/492MHz。
5. **自测项互相污染**：`D_CALL_SUM` 被 `smp_parallel` 的归约结果覆盖（CALL_SUM ≠ CALL_EXP 假失败），改为独立槽位记录；迁移测试被"唤醒广播"干扰（第三个 AP 把目标队列里的线程偷走，MIG_TO=3 而期望 2），测试期间置 `smp_steal_off=1`、测毕恢复；单 AP 场景下迁移/均衡测试写 `0xFFFFFFFF` 表示 N/A，避免误判失败。

#### 1.71（补记：CPU 使用率统计）

- 新增 `cpustat.c`：BSP 走 PIT tick、AP 走 LAPIC timer tick，窗口 100 tick≈1s 锁存百分比；统计块**必须放固定物理页 `0xB000`**（放 `.data` 里每次 tick 写"含已翻译代码的 4K 页"，同样触发 `record_save`）。
- `tm2.c`：进程页新增 `CPU%` 列；性能页新增 `CPU CORES` 每核面板；总 CPU% 改由 `cpustat_total_pct()` 提供。
- 当时 4 核 AP 唤醒仍卡在 `smp_udelay` 空转，所以 `run.bat` 被临时改成 `-smp 1`——**本轮已修好并恢复 `-smp 4`**。

#### 1.72（本轮新增）

1. **LAPIC 定时器标定**：新增 `smp_timer_calibrate()`（`TCCR 0x390` 采样 + PIT 窗口，三次采样取最小），得出 **LAPIC 输入时钟 = 1 GHz ±0.01%**；`smp_timer_ticr` 成为全局量并被 AP 使用，10ms 节拍 `TICR=10,000,250`。两次独立启动重复一致。槽位：34 `CAL_TICR`、35 `CAL_CNT`、36 `CAL_HZ_M`、37/38 `PAR_OUT/PAR_SEQ`。
2. **任务管理器绘制修复（每核面板 + 进程页）**（原来四个格子全是"垃圾蓝底 + 文字打架"，进程页表头与选中行也是蓝底、`CPU%` 列后面还跟着 `%P` 残字）：
   - `boxfill8()` 吃的是 **8bpp 调色板索引**，而 sheet 已经是 32bpp，旧代码把 `gdi_rgb()` 的 24 位色强转 `unsigned char` 当索引用 → 整格涂成错误颜色。改为全走 GDI：`gdi_brush/gdi_fillrect/gdi_rect/gdi_text`。
   - 格子高度 36px → **44px**、行距 40 → 52，标签行（`CPU0`）与百分比行不再互相压字。
   - `uhnum()` 只写它产生的数字位、不清零也不补空，复用同一缓冲写更短的值会留下上次的尾巴（显示成 `0%U1`、`0%0%`）；新增 `unum_s()`（先清零 15 字节再写数字 + 可选后缀）替代所有 `uhnum` 拼接。
   - 百分比改为"槽 + 从左填充的进度条 + 条内数字"，≥70% 红、≥35% 橙、其余绿；`cpustat_cpu_pct()` 返回 -1 的核显示灰色 `offline`。
   - **进程页**：同一批调用里还有 5 处 `boxfill8(..., (unsigned char) gdi_rgb(...))`（表头带、3 处选中行高亮），全部改成 GDI 填充 `ufill()`，表头恢复浅灰蓝、选中行恢复淡蓝；`CPU%` 列改用 `unum_s()`（先清零再写数字和 `%`），不再出现 `0%0%` / `0%P` 这类残字。
3. **版本与交付**：`about.c`/`bootpack.c`(4 处)/`ui2.c`(2 处) 版本串 `1.70 → 1.72`；`run.bat` 恢复 `-smp 4`；`SystemKernel.exe` **552,468B**、`myos.img` 192MB（kernel 1104 sectors @LBA4100）。

#### 4 核验证数据（`-smp 4`，`xp /128xw 0xa000` 实测）

| 项 | 槽位 | 实测 |
|---|---|---|
| NCPU / AP_ON / ONLINE | 3 / 13 / 14 | 4 / 3 / **4** |
| IPI_OK / TLB_OK / TSS / CALL_OK | 19 / 20 / 21 / 22 | 3 / 3 / 0x15F8 / 3 |
| CALL_SUM = CALL_EXP | 23 / 24 | 0x17E80000 = 0x17E80000 |
| SEQ_SUM = PAR_SUM | 25 / 26 | 0x07F80000 = 0x07F80000 |
| THR_OK | 29 | 3 |
| CAL_TICR / CAL_CNT / CAL_HZ_M | 34 / 35 / 36 | 10,000,9xx / 20,000,2xx / **1000MHz** |
| JOB_OK / JOB_MASK | 69 / 72 | 8 / 0x0E |
| LOCK_OK / 计数 | 96 / 97,98 | 3 / 8000 : 8000 |
| ANY_OK / STEAL | 101 / 104 | 4 / 4 |
| PR_OK / PRIO_OK (HI:LO) | 109 / 114,115 | 1 / 1（9 : 3） |
| MIG_OK (1→2) / 次数 | 117 / 120 | 1 / 5,303 |
| BAL_MOVED | 121 | 1 |

- 串口：3 轮 `W sipi/W ack` + `SMP: online==00000004` + `SMP: bring-up done, online==00000004` + `DWM: compositor online`，无 `record_save` 断言。
- 桌面与登录屏正常，右下水印 `Alpha 1.72`；**任务管理器进程页 + 性能页常开 60 秒，QEMU 进程存活**（`BUG-2026-1222-TM` 本轮未复现，但未做"反复刷新/切标签 60 秒"的加压复测，仍挂账）。

#### 已知遗留（本轮没做）

- **BSP 的 CPU% 常显 100%**：桌面合成线程 `dwm` 长期占用 BSP，而 `cpustat_tick_bsp()` 只把"当前是 idle 任务"算空闲；等 `dwm` 有了消息等待阻塞（真正让出 CPU）后才会回落。AP 侧 0% 是对的（AP idle 循环 `cur_thread=-1` 不计忙时）。
- **TLB shootdown** 仍依赖 PAE/分页（当前 32 位无分页，`INVLPG` 无意义）；**IOAPIC 中断派发**未做（仍走 8259 + LAPIC timer）；**大小核调度策略**只做了拓扑识别与"E 核不接高优先级"的挑选规则，未做迁移冷却；**FPU/SSE 现场保存**（`fxsave/fxrstor`）未做，是上 ring3 任务调度的前置；**任务级分核调度**（ring3 任务接 per-CPU 队列）未做。

### 32 位线 Alpha 1.65 进展与阻塞项（2026-12-22 本轮）

**本轮已完成（32 位主线，E:\OSDev\myos\haribote，产物 SystemKernel.exe 530,208B / myos.img 192MB）**

1. **SMP 地基打通（台账 9.1 第一步）**：新增 `smp.c`（617 行）+ `smp_tramp.nas`（70 行，4096B 实模式 trampoline blob）。
   - `smp_early()`：遍历 EBDA(0x40E) 与 0xE0000-0xFFFFF 找 RSDP（20 字节校验和）→ 校验 RSDT → 解析 MADT（LAPIC MMIO 基址 + type 0 处理器表）。**必须在 `memtest()` 之前调用**：内存测试会把 ACPI 表写坏，之后解析拿到随机值（本轮踩过，实测 r=-4）。
   - `smp_trampoline_reserve()`：`memman_alloc(0x8000)` 拿 0x1000 起 8 页、回吐 0x1000-0x6FFF 共 6 页，把 **0x7000（trampoline）与 0x8000（诊断页）钉死**，页面分配器永不发放。
   - `smp_init()`：使能 BSP LAPIC（SVR=0x1FF）→ 逐 AP 分配 16KB 私有栈 → 写 trampoline 参数块（0x7EF0 入口偏移 / 0x7EF4 选择子 0x10 / 0x7F04 栈顶 / 0x7F08 核号 / 0x7F0C APIC id / 0x7F30 GDTR）→ INIT（0x6500 断言 + 0x4500 撤销）→ SIPI ×2（向量 7 → 0x7000）→ 轮询 online。
   - AP 路径：实模式写诊断槽 0xA1 → 置段/A20(0x92) → LGDT → CR0.PE → 远跳 `0x18:0x703B`（flat 4GB 代码）→ 写 0xA2 → 载 DS/ES/FS/GS/SS=0x08、`ESP=[0x7F04]` → `RETF` 到 `0x10:smp_ap_enter` → 写 0xA3。
   - `smp_ap_enter()`：`lgdt` 切到**真 GDT(0x270000)**、`lidt` 载共享 IDT（AP 复位后 IDTR base=0，不继承 BSP）、使能自身 LAPIC、置 online、`sti/hlt` 待命。
   - IPI：`0x80` 重调度 / `0x81` TLB shootdown（32 位暂无分页，先记 invlpg 原语）/ `0xFF` 伪中断仅 IRETD；`smp_lock/smp_unlock`（cli + xchg32）。
   - **实测（QEMU 11.2.0）**：`-smp 4` → M_REAL/M_PM/M_C = A1/A2/A3、`AP_ON=4`、`ONLINE=4`、`IPI_OK=3`、`TLB_OK=3`，四核全在 idle；`-smp 2` → 2 核、IPI_OK=1；`-smp 1` → 单核优雅退化（LAPIC 仍可用、不发 IPI），桌面/登录屏正常，无 panic。

2. **隐藏致命 bug：内核加载被截断在 512KB（本轮最关键修复）**。`asmhead.nas` 里搬内核长度是硬编码 `MOV ECX,512*1024/4`，而 1.65 的 `SystemKernel.exe` 已到 530KB —— 尾部（bin2obj 出来的 4096B trampoline blob）**根本没被搬到 0x280000**，运行时读到的 `smpblob` 全是 0。症状极具误导性：AP 被 SIPI 唤醒后从 0x7000 一路执行零字节（`add [eax],al`），EIP 爬到 0x7E08 撞上 GDT 字节后死掉，看起来像"AP 完全没启动"。
   - 修法：`ipl32.nas` 把镜像生成器回填的扇区数保存到 0x0500，`asmhead.nas` 按"总字节数 − bootpack 偏移"算拷贝长度（1MB 上限守卫，取不到扇区数时回落 512KB）。**任何后续内核长大都不再被截断**。

3. **临时 GDT 与 blob 的踩坑（必须记住）**：trampoline 是整页 4096B，临时 GDT 放在页内 0x7E00。若在写 GDT 之后再拷贝一次 blob，GDT 会被零字节覆盖 → AP 的 `LGDT` 装载空描述符 → 远跳 #GP → **三连故障导致整机复位**（表现为开机画面反复重来、diag 槽前后自相矛盾）。因此 **blob 只允许在 GDT 写入之前拷一次**，代码里已加注释锁死。

4. `smp_init()` 调用点前移到 `smp_trampoline_reserve()` 之后、`task_init/task_run` 之前：避免在任务上下文里长时间轮询导致调度器被切走（1.5x 早期版本出现过 `farjmp` selector 读到垃圾 → GPF 的先例）。

5. 版本号统一刷到 **Alpha 1.65**（about.c 1 处、bootpack.c 4 处、ui2.c 2 处）；`run.bat` 加 `-smp 4`。

**已知阻塞项 / 下一步（32 位 SMP）**

- ⬜ **每核 TSS + `ltr`**：AP 目前只跑 ring0（无 ring3 任务、无 AP 调度），一旦要在 AP 上跑用户任务必须先给每核 TSS 描述符。
- ⬜ **分核调度**：现在 AP 只 `sti/hlt` 待命，所有任务仍在 BSP 上跑；调度器（`sched.c`）还是单核模型，需要 per-CPU 运行队列 + 跨核唤醒（IPI 0x80 原语已就绪）。
- ⬜ **TLB shootdown 实装**：32 位内核尚未开分页（无 CR3 切换），`smp_invlpg` 目前是空转占位；等 9.2 的 PAE/分页落地后再接批量 shootdown。
- ⬜ **ACPI 拓扑细化**：MADT 只取了 apic id，尚未解析 package/core/SMT 层级与 P/E 核标识（超线程/大小核要求见第 22 行硬指标）。
- 诊断页约定（0x8000 起，每槽 4B，QEMU monitor `xp /32xw 0x8000` 可读）：4=BSP+1、5=LAPIC VER、6=SVR、7=ICR INIT、8=ICR SIPI、9=ESR、10~12=AP 三段标记(A1/A2/A3)、13=AP_ON、14=ONLINE、17=AP 入口偏移、18=GDTR 基址、19=IPI 回环计数、20=TLB 计数。**串口在高频输出时会整段丢字节，不能用来判定 AP 是否启动**，一律看诊断槽。

### 32 位线 Alpha 1.66 进展与阻塞项（2026-12-22 本轮续作）

**本轮已完成（继续 32 位 SMP 地基，`E:\OSDev\myos\haribote`，产物 `SystemKernel.exe` 539,736B / `myos.img` 192MB / Alpha 1.66）**

1. **每核 TSS + `ltr`**：GDT 索引 700+ 每核一份 TSS（104B，避开任务 TSS/LDT 区：`TASK_GDT0=3`、`MAX_TASKS=100`）。`esp0` 指向该核私有栈、`ss0=0x08`、`iomap=0x40000000`（无 IO 位图）；AP 在 `smp_ap_enter()` 里 `load_tr` 自己的选择子。**实测四核 TR = 0x0018（BSP 原 idle 任务）/ 0x15E8 / 0x15F0 / 0x15F8**，每核独立。这是"AP 将来跑 ring3 任务"的落地栈前提。
2. **跨核内核调用（IPI 0x82）**：`smp_call(cpu, fn, a, b, &ret)` 把任意内核函数投给指定 AP，在中断上下文执行并回值；handler 内用 `RDTSC` 记录该核实际执行拍数（`work_cyc`）。启动自测：3 个 AP 全部回值，**CALL_OK=3、CALL_SUM=CALL_EXP=939**（(101/102/103×3+7)）。
3. **并行归约 `smp_parallel()`**：把 `[base, base+len)` 按在线核数切片，每核算自己那片、结果相加（交换律聚合，如校验和）。启动自测用 1MB 块：**SEQ_SUM = PAR_SUM = 0x07F80000**（四核与单核结果逐位一致）；单核 126.4M 拍 vs 四核最慢片 33.4M 拍 → **≈3.8x**（`-smp 2` 为 1.9x）。这证明 AP 上跑的是真并行计算，不再只是"回一个 IPI"。
4. **AP 上的内核线程调度骨架**：每核 32KB 线程栈 + per-CPU 单生产者/单消费者环形就绪队列（BSP 投、本核取，无锁）+ 汇编上下文切换 `smp_ctx_switch(save_esp, load_esp)`（保存 EBP/EBX/ESI/EDI）+ `smp_thread_boot` 初始帧 + 线程退出/让出回 idle + AP 主循环 `smp_ap_idle()`（hlt 醒来取线程）。启动自测：3 个线程分别在 3 个 AP 上各算一片，**THR_OK=3、THR_SUM=THR_EXP=0x07F80000**。
5. **诊断槽扩展**（0x8000 起，32 槽，`xp /32xw 0x8000`）：21=TSS 选择子、22/23/24=跨核调用 ok/sum/exp、25/26/27/28=seq_sum/par_sum/seq_cyc/最慢片 cyc、29/30/31=线程 ok/sum/exp。另把 0~3（RSDP/MADT/LAPIC/NCPU）在 reserve 清零后**重新回写**，消除"槽位凭空消失"的假象。
6. **回归**：`-smp 4` / `-smp 2` / `-smp 1` 全部通过（单核优雅退化、不发 IPI、自测整段跳过）；登录屏、桌面 19 图标、任务栏、水印 `Alpha 1.66` 正常；版本串统一刷到 1.66（about.c 1 处、bootpack.c 4 处、ui2.c 2 处）。

**本轮新增的坑（下一轮别再踩）**

- 并行归约里 **BSP 只能算第 0 片 + 尾部余量**：第一版写成"算 `[0, nth*slice)` 再叠加线程结果"，与线程覆盖区重叠，总和变成 1.5 倍（实测 200,540,160 vs 应为 133,693,440），已修。
- **TSC 跨 vCPU 不可比**：在 BSP 上测"整体并行耗时"得到 4G 拍的假数（QEMU 各 vCPU 虚拟时钟漂移）。加速比只能用"**每核自己测自己那片**"、取最慢片与单核比较，才是可靠口径。
- 调用体/线程体必须是**短的纯计算**：不得睡眠、不得抢 BSP 已持有的锁；GUI、窗口、消息、文件系统仍全部绑在 BSP。

**已知阻塞项 / 下一步（32 位 SMP，按顺序）**

- 🟡 **分核调度（任务级）**：内核线程骨架已在 AP 上跑通，但 `sched.c`/`taskctl` 仍是单核模型，窗口/消息/合成器是全局状态。任务迁到 AP 前必须先补**全局内核锁分层**（否则窗口数据竞态），再上 per-CPU 运行队列 + 任务 `cpu` 亲和字段 + 跨核唤醒。
- ⬜ TLB shootdown 实装：仍等 9.2 PAE/分页落地。
- ⬜ MADT 拓扑层级（package/core/SMT、P/E 核标识）。
- ⬜ 每核 LAPIC timer、IOAPIC 中断派发：AP 目前只靠 IPI 唤醒，无本地定时器抢占（内核线程是合作式调度）。

### 32 位线 Alpha 1.68 进展与阻塞项（2026-12-22 本轮续作 3）

**本轮已完成（32 位 SMP 地基第三批：全局内核锁 + per-CPU 运行队列/工作窃取 + 大小核识别，`SystemKernel.exe` 546,084B / Alpha 1.68）**

1. **全局内核锁（BKL，带层级）**：`smp_bkl_enter(cls)` / `smp_bkl_leave()`，`cli + xchg` 抢锁、保存并恢复调用者的 IF（不再无条件 `sti`）、记录持有者核号与持锁拍数上限；层级按 `KLC_CORE(3) → KLC_GUI(2) → KLC_FS(1) → KLC_NET(0)` 递减获取，`smp_bkl_enter_cls()` 发现逆序只记 `order_bad` 计数、不静默死锁。**实测：4 核各 20,000 次临界区自增，总计 `80,000 = 80,000`（一次不丢），争用 `BKL_CONT=72,899`、逆序 `BKL_BAD=0`。** 这是后续把窗口/消息任务迁到 AP 的前提。
2. **per-CPU 运行队列（替换原来的 SPSC 环形）**：任意核可投递（`smp_runq_lock` 保护的环），本核取队首，队满返回失败；投递后**广播 0x80 唤醒所有在线 AP**（原来只叫醒队长，导致空闲核睡着不参与）。新增 `smp_thread_steal()`：本核空了就去最忙的别的队列**摘队尾**，摘一次 `smp_runq_steal++`；线程新增 `affinity`（`cpu`）与 `run_cpu` 字段，可核查真实执行核。
3. **工作窃取实测**：故意把 4 个 256KB 计算线程全投到同一个 AP，其余核必须偷走——`ANY_OK=4`、`ANY_SUM=ANY_EXP=0x07F80000`、`STEAL=2~4`、`ANY_MASK=0x0000000E`（核 1/2/3 都跑到了）。改之前 `STEAL=0`、`MASK=0x2`（全挤在一个核上串行），根因就是只唤醒队长的 IPI。
4. **大小核识别（拓扑补最后一块）**：`CPUID.7.0:EDX[15]`（混合封装标志）+ `CPUID.1A EAX[31:24]`（0x40=Atom/E 核、0x20=Core/P 核）落到 per-CPU `topo_hybrid/topo_ctype`，汇总出 `HYBRID`、`CTYPE`、`HETERO`（是否两种核）。QEMU 无该 leaf → 全 0，属预期；真机首启看槽 106~108 即知是否大小核。
5. **诊断槽**：`96/97/98=LOCK_OK/VAL/EXP`、`99/100=BKL_CONTEND/BAD`、`101~105=ANY_OK/SUM/EXP/STEAL/MASK`、`106~108=HYBRID/CTYPE/HETERO`；清零与读取范围扩到 128 槽（`xp /112xw 0x8000` 够用）。
6. **回归**：`-smp 4` 全通（TOP/JOB/THR/CALL/PAR 与 1.67 一致），桌面 19 图标 + exe 图标 + 任务栏、水印 `Alpha 1.68` 正常。

**本轮记录的问题（下一轮别再踩）**

- **只唤醒队长的 IPI 会让工作窃取彻底失效**：投递只发给目标核时，其他核睡在 `hlt` 里永远不会回来看队列，`STEAL=0`、任务全挤一个核。凡是"改动队列内容"的投递都要广播唤醒，或给空闲核留一个周期性唤醒源（下一批的 LAPIC timer 正好解决）。
- BKL 是**不可重入**的大锁：同一核里 `enter` 两次会自锁。约定：GUI/FS/NET 各自只在自己那一层进一次；跨层调用必须按 CORE→GUI→FS→NET 顺序。
- 窃取走**队尾**：队首是原属主的热点线程，偷队尾对缓存的破坏最小。

**已知阻塞项 / 下一步（32 位 SMP，按顺序）**

- 🟡 **任务级分核调度**：BKL + per-CPU 队列 + 窃取 + 亲和字段都已就位，下一步是把 `sched.c`/`taskctl` 里的 ring3 任务模型接上这两样（任务→线程映射、跨核迁移、唤醒路径加锁），再把只读任务（如搜索索引、计算）先放出去跑；GUI/窗口/消息仍绑 BSP。
- ⬜ 每核 LAPIC timer + 抢占：现在 AP 是合作式（跑完才回 idle），没有时间片；上了本地定时器才能真抢占，也顺带给空闲核一个周期唤醒源。
- ⬜ TLB shootdown 实装（等 PAE 分页）；⬜ 大小核调度策略（P 核优先高优先级、E 核只接后台）——识别已就绪，策略待调度器接入。

### 32 位线 Alpha 1.69 进展与阻塞项（2026-12-22 本轮续作 4）

**本轮已完成（32 位 SMP 地基第四批：每核 LAPIC timer + 抢占式时间片，`SystemKernel.exe` 547,324B / Alpha 1.69）**

1. **每核本地定时器**：新增 `smp_lapic_timer_start(count)`——`TDCR=0x0B`（divide by 1）、`LVT_TIMER(0x320)=0x83|periodic(0x00020000)`、`TICR=0x00100000`；在 `smp_ap_enter()` 里 `lapic_enable()` 之后启动。每个 AP 从此有自己的节拍源，空闲核不再只能睡等 IPI（1.68 遗留的"空闲核永久 hlt"问题在这一层收口）。
2. **中断通道**：IDT 新增 0x83 门（`set_gatedesc(idt+0x83, asm_inthandler83, 2*8, AR_INTGATE32)`）+ `naskfunc.nas` 桩 `_asm_inthandler83`（PUSH ES/DS、PUSHAD、段置平、PUSH 0x83、CALL `_smp_ipi_handler`、POPAD、IRETD）；`smp_ipi_handler` 里 timer 分支**先 `lapic_eoi()` 再进调度**，其余向量仍走末尾统一 EOI。
3. **抢占实现**：`smp_preempt_on` 打开且本核有当前线程时累计 `t->slice`，达到 `smp_slice_ticks`（当前 1 tick）就置 `state=4`（"被抢占且已重新入队"）、`smp_thread_enqueue_local()` 本地入队（**不发 IPI**，避免自己唤醒自己）、`smp_ctx_switch(&t->esp, smp_cpu[idx].idle_esp)`。中断处理剩下的部分就悬在该线程自己的栈上，线程下次被调度时从这一点恢复、正常 unwind 到 `iret`。`smp_ap_idle` 收尾改三态：`state==3` 记账退出、`state==1` 合作式让出重新 push、`state==4` 什么都不做（否则重复入队）。
4. **抢占自测 `smp_preempt_test()`**：把两个**纯计算死循环**线程（`smp_pr_worker`，各自累加 `smp_pr_cnt[slot]` 直到 `smp_pr_stop`）投到同一个 AP，BSP 轮询判据 = 两边计数都 >2000 **且** 抢占次数 ≥3（后者是关键，见下方"踩的坑"）。实测 `-smp 4`：**PR_OK=1、PR_C0=36,192、PR_C1=68,782、PR_TICKS=79、PR_SLICES=4**，同轮 `ONLINE=4`、`LOCK_OK=3`、`ANY_OK=4`、`STEAL=4`、`THR_OK=3` 全绿——两个永不 yield 的线程在同一核上真正交替推进，且不破坏既有 BKL / 工作窃取 / 内核线程功能。
5. **诊断槽**：`109/110/111/112/113 = PR_OK / PR_C0 / PR_C1 / PR_TICKS / PR_SLICES`；读取宽度再扩到 `xp /128xw 0x8000`（`t2.py`、`xpdump.py` 已同步）。
6. **回归**：`-smp 4` 桌面 19 图标 + 桌面 exe 图标 + 任务栏正常，水印 `Alpha 1.69`；版本串 7 处（about.c 1、bootpack.c 4、ui2.c 2）。

**本轮踩的坑（下一轮别再踩）**

- **抢占判据不能只看"两个计数器都在涨"**：轮流跑也可能是"一个先跑完一轮、另一个后来居上"，首版只判 `c0>2000 && c1>2000`，在只有 2 次抢占的情况下也报 PASS，证据太弱。加上 `smp_preempt_slices >= 3` 之后才是"定时器反复夺走 CPU"的硬证据（实测 4 次）。
- **EOI 必须先于切换**：若把 EOI 留在 handler 末尾，被抢占的线程在恢复前一直没 EOI，该核的后续定时器中断会被 ISR 挂住、抢占变成一次性。
- **中断里换栈 = handler 剩余部分钉在线程栈上**：所以线程栈按 32KB 给、handler 里不得把"需要跨切换保存"的状态放在栈上再指望它；`smp_ctx_switch` 返回后本核的 `cur_thread` 快照已经过期，不能再拿它做判断。
- **合作式让出（state=1）与抢占（state=4）必须分开**：合并处理会让 idle 把已经重新入队的线程再 push 一次，队列里出现重复项（表现为同一线程被两个核同时跑）。

**已知阻塞项 / 下一步（32 位 SMP，按顺序）**

- 🟡 **任务级分核调度**：BKL、per-CPU 运行队列、窃取、亲和字段、抢占式时间片**都已就位**，缺的是把 `sched.c`/`taskctl` 的 ring3 任务模型接上（任务→线程映射、跨核迁移、唤醒路径加锁）。GUI/窗口/消息/文件系统仍绑 BSP。
- ⬜ TLB shootdown 实装（等 9.2 PAE 分页；64 位线已有 0x81 远端 `invlpg` 原语可照搬，32 位目前只计数）。
- ⬜ IOAPIC 中断派发：AP 现在只有 IPI + LAPIC timer，键盘/磁盘/网卡中断仍全在 BSP 的 PIC 上。
- ⬜ 大小核调度策略（P 核优先高优先级、E 核只接后台）——识别已就绪（槽 106~108），策略未接。
- ⬜ 定时器频率标定（`TICR=0x00100000`、divide 1，实测 79 ticks / 轮询窗口，具体 Hz 未测）；⬜ 上用户态前必须补 `fxsave/fxrstor`（现在抢占不保存 FPU/SSE 现场）。

### 32 位线 Alpha 1.67 进展与阻塞项（2026-12-22 本轮续作 2）

**本轮已完成（32 位 SMP 地基继续：CPU 拓扑枚举 + 全局工作队列，`SystemKernel.exe` 543,212B / Alpha 1.67）**

1. **CPUID 拓扑枚举（每核执行）**：新增 `smp_cpu_info()`，BSP 直调、AP 经 `smp_call` 调用，一次取全：最大基本 leaf、leaf 1 EBX[23:16] 逻辑核数 + EDX[28] HTT、leaf 0xB（x2APIC 层级：subleaf 0=SMT、1=核、2=包，EAX[4:0] 为 id 位移）得出 **线程/核**、**物理核/包**、**包 id**；无 leaf 0xB 的机器回退 leaf 4（最后一级缓存共享数，EAX[31:26]+1）与 `0x80000008` ECX[7:0]（AMD 核数）。结果落 per-CPU `topo_smt/topo_core/topo_pkg/topo_maxleaf/topo_logical`，`smp_topo_collect()` 汇总取最大值 + 数不同 package。
2. **两条路径都实测过**：
   - 默认 `qemu-system-i386`（无 leaf 0xB，maxleaf=4）→ 回退路径：`SMT=1 / CORE=4 / PKG=1 / LOGICAL=4`；
   - `qemu-system-x86_64 -cpu max -smp 4,cores=2,threads=2`（maxleaf=0xD，有 0xB）→ `SMT=2 / CORE=2 / PKG=1 / LOGICAL=4`，与 `-smp` 拓扑参数逐项吻合。
3. **全局工作队列（工作窃取）**：32 槽作业表（state 0=free/1=ready/2=running/3=done）、`smp_lock` 保护的 `smp_job_submit()`、`xchg32` CAS 的 `smp_job_claim()`、`smp_job_wake_all()` 向所有 AP 广播 0x80；AP 在取不到内核线程后再顺手领作业。启动自测提交 8 个 64KB 计算任务、**不指定核**：`JOB_OK=8`、`JOB_SUM=JOB_EXP=0x03FC0000`、`JOB_MASK=0x0000000E`（3 个 AP 各自领到，BSP 忙时不参与）。
4. **诊断槽扩展**：`64=TOP_SMT`、`65=TOP_CORE`、`66=TOP_PKG`、`67=TOP_MAXLEAF`、`68=TOP_LOGICAL`、`69/70/71/72=JOB_OK/SUM/EXP/MASK`、`73~76=BSP CPU 签名`（73=leaf0 EAX、74=厂商 EBX、75=leaf1 EAX、76=leaf1 EBX），读取宽度改为 `xp /96xw 0x8000`。真机首启先看 73~76 就能判 CPU 型号族与 leaf 上限。
5. **回归**：`-smp 4` 全通（NCPU=4、ONLINE=4、TR 四核各异、CALL_OK=3、PAR_SUM 与 SEQ_SUM 一致、THR_OK=3、TOP/JOB 全绿），登录屏 → 桌面 19 图标 + 桌面 exe 图标、任务栏、水印 `Alpha 1.67` 正常；版本串刷到 1.67（about.c 1 处、bootpack.c 4 处、ui2.c 2 处）。

**本轮踩的坑（下一轮别再踩）**

- **0x8090~0x80A4 被 `bootpack.c` 的启动阶段标记占用**（写 0xb1~0xb6），正好压住 36~41 号槽，一度让 `JOB_MASK` 读出 180、`TOP_LOGICAL` 读出 181 这种"假数据"。新槽一律从 **64** 起；以后加槽先确认 0x8090 这段没被别人的调试标记占用。
- **gas2nask 不认 `cpuid`**：在 C 里写 `__asm__("cpuid")` 会被 `gas2nask` 直接 `skip:cpuid` 报错，CPUID 只能放 `naskfunc.nas` 的桩里（可用 `DB 0x0f,0xa2` 硬编码）。
- **汇编桩取参数必须先建帧**：`PUSH EBP; MOV EBP,ESP` 之后再 `PUSH EBX/ESI`，按 `[EBP+8]/[EBP+12]/[EBP+16]` 取；直接按 `[ESP+12]/[ESP+16]/[ESP+20]` 取会整体错一格（第一版就是这样把 leaf 当成 out 指针，`CPUID` 结果写去别处，槽位读到的是 CPUIH 特征残值 0xB5/0xB6）。
- **qemu32 的 leaf 0 只报到 4**：0xB 分支在 `qemu-system-i386` 上永远走不到，要验这条路径得用 `qemu-system-x86_64 -cpu max`（测试脚本 `E:\OSDev\test\smp\t2x.py`，`-smp` 可传 `4,cores=2,threads=2`）。

**已知阻塞项 / 下一步（32 位 SMP，按顺序）**

- 🟡 **任务级分核调度**：AP 上已能跑内核线程和工作队列，但 `sched.c`/`taskctl` 仍是单核模型，窗口/消息/合成为全局状态。任务迁 AP 前必须先做**全局内核锁分层**，再上 per-CPU 运行队列 + 任务 `cpu` 亲和 + 跨核唤醒。
- ⬜ TLB shootdown 实装：仍等 9.2 PAE/分页落地（64 位线已有 0x81 远端 invalidation 原语可照搬）。
- ⬜ 每核 LAPIC timer、IOAPIC 中断派发：AP 目前只靠 IPI 唤醒，内核线程仍是合作式调度。
- ⬜ 大小核 P/E 识别：64 位线已用 CPUID.7.0:EDX[15] + CPUID.1A，32 位待搬（拓扑槽已预留，只在 `smp_cpu_info` 补两行）。


## 一、环境与命令

| 项 | 值 |
|---|---|
| 工程根 | `E:\OSDev\myos` |
| QEMU | `D:\Program Files\qemu\qemu-system-i386.exe` |

```bat
:: 内核
cd E:\OSDev\myos\haribote && ..\..\z_tools\make.exe -r
:: 合成器
cd E:\OSDev\myos\dwm && ..\..\z_tools\make.exe -r
:: 镜像 + 安装盘
cd E:\OSDev\myos && python tools\mkdisk.py --vhd && python tools\mkiso.py
:: 交付产物复制到 OSBuild
copy /Y E:\OSDev\myos\haribote\SystemKernel.exe E:\OSDev\OSBuild\
copy /Y E:\OSDev\myos\dwm\dwm.exe E:\OSDev\OSBuild\
copy /Y E:\OSDev\myos\myos.img E:\OSDev\OSBuild\
copy /Y E:\OSDev\myos\myos.vhd E:\OSDev\OSBuild\
copy /Y E:\OSDev\myos\myos-install.iso E:\OSDev\OSBuild\
:: 测试镜像单独输出
python tools\mkdisk.py --vhd --outdir E:\OSDev\test
```

交付硬限制：镜像与可执行统一放 `E:\OSDev\OSBuild`（含 `run.bat`，`-m 256`）。版本号一律 `Alpha x.x`；交付前清理 `.lst/.obj/.map/.bim/.hrb/.gas`，保留 `.nas/.sys/.bin`。

**每轮结束硬限制**：自动统计当前总代码量（haribote/dwm 的 `.c/.h/.nas` + `tools` 的 `.py`，含空行注释、不含中间产物），刷新写入交付目录 `MyOS-代码量统计.md`；代码量与版本号同步更新到本清单附录 G。

### 地基优先路线（用户硬原则：先把系统地基夯实，再做上层应用与兼容）

> 不允许用新功能堆在内核里绕开地基缺口；每一步都要能独立编译、可启动、可冒烟。上下文不足时新开窗口续作，不在残量上下文里起做不完的地基改动。

1. **#40 PE/exe/dll 闭环**：`pe.c` 补段/重定位/导入表/资源解析，打通 dll 动态链接；先用最简单的原生 Win32 PE 程序跑通。
2. **#58 → #57 进程隔离与崩溃回收**：独立任务/地址空间隔离；进程崩溃只回收该进程、可重启，内核仅做最小 panic 上报，不拖死整机。
3. **#52 厂商驱动加载器 + IRP 兼容层**（依赖第 1 步 PE 加载闭环）：段/重定位/导入表解析 → 导出函数调用约定适配 → IRP 最小子集（`DriverEntry`/`AddDevice`/`StartIo`/`DispatchXxx`）→ 电源/PNP 最小状态机；先以 QEMU e1000/virtio 网卡打通第一例。
4. **内存底座 9.2**：32 位先上 PAE（PFN 数据库、direct-map/highmem 临时映射、IDE DMA bounce buffer）；再做 64 位长模式 + 4 级页表，并把图形栈接通。
5. **9.1 多核 SMP（32/64 位均强制）**：ACPI MADT → LAPIC/IOAPIC 接管（关 8259A）→ 拓扑解析（包/物理核/SMT 线程层级、大小核标识）→ trampoline + INIT/SIPI → 每核 TSS/`%gs` 私有区 → 自旋锁（含 irqsave）→ 分核调度 + IPI + TLB shootdown；调度识别 SMT 兄弟与大小核异构；第一版 AP 只跑无 UI 的活，图形栈绑 BSP。
6. **图形 / 音频底座**：通用显示驱动框架 + VBE 兜底（兼容 VMware/Bochs/QEMU 与 AMD/NVIDIA/Intel 真机显卡）；声卡 ADC + DMA 环形缓冲采集通路。

**本轮进度（1.50，地基第一批）**：
- 第 1 步 #40 PE 闭环：🟡 部分完成。已补按序号导出/导入、资源三级目录解析、RVA 越界守卫。**1.53 已落地**：① **DllMain 入口调用**——`pe_invoke_dllmains()` 在 EXE 导入绑定成功后、ring3 入口前，按 stdcall 经 naskfunc 桩 `pe_call_dllmain(entry, hinst=img, reason=1=DLL_PROCESS_ATTACH, reserved=0)` 调各 DLL 的 AddressOfEntryPoint（可选头 0x10），入口为 0 或越界则跳过；无 C runtime/TLS，TLS 回调先忽略。② **导入递归 + 深度/循环防护**——`pe_load_module` 映射后递归绑定本 DLL 自身导入表（`pe_bind_imports(..., depth+1)`）；`PE_MOD` 加 `loading/bound` 状态，同名且正在加载判环（A→B→A 直接返回失败），最大深度 `PE_MAXDEPTH=8`，超限返回 -12。**待续**：③ **Win32 API 转发子集**：现有 `pe_is_win32` 直接拒绝 KERNEL32/USER32 等；后续先转发 MyOS 已有的等价调用（文件/线程/时间等），缺的 API 仍返回未实现，不伪造成功。④ QEMU 回归：镜像内尚无原生 PE 测试二进制（现有 GVIEW.EXE 为 flat Hari 映像），待 PE 工具链产出最简原生 PE / 相互依赖的两个 MyOS DLL 后，验证导入解析与 DllMain 不崩。注：DllMain 桩按 stdcall（callee `ret 0xC`）约定；若将来加载本工具链 cdecl 自编译 DLL，需另补调用约定适配。
- 第 2 步 #58/#57 崩溃回收：🟡 骨架完成。9 个异常向量统一分发；ring3 崩溃任务移出队列并记录、复用 end_app 退出；ring0 dump 后停机。待续：崩溃任务映像/窗口/定时器完整回收、独立地址空间隔离（依赖第 4 步分页）。
- 第 3 步 #52 驱动加载器 + IRP：⬜ 待续。现有 `drvreg.c` 仅有内置 ID 匹配表 + 空 probe，动态 `.sys` 未做 PE 解析/入口调用；IRP 最小子集（`DriverEntry`/`AddDevice`/`StartIo`/`DispatchXxx`）与电源/PNP 状态机未建。
- 第 4 步 9.2 PAE/64 位：🟡 64 位试验内核已在独立目录 `E:\OSDev\myos64` 跑通（MSVC x64 + nasm 2.16.03 + link PE32+ + `tools/pe2flat.py` 转 flat；构建 `powershell -ExecutionPolicy Bypass -File .\build.ps1`）。已落地：MBR→head 实/保护/长模式切换、4 级页表（PML4@0x1000/PDPT@0x2000，1GB 大页恒等映射 0–4GB，覆盖 LAPIC/IOAPIC MMIO 0xFEE00000）、64 位 IDT 256 门、FPU/SSE 初始化、物理帧位图分配器 + 堆分配器 `kmalloc/kfree`（统计/保留低 1MiB 与栈保护区；1.57 补隐式头空闲链表，首次适配分配 + kfree 回收入链；1.58 补回收入链时与物理相邻后续空闲块的**前向合并**，暂无 footer/后向指针，前一邻居暂不反向合并）、ACPI MADT 枚举（CPUs/LAPIC 基址/IOAPIC 数，QEMU `-smp 4` 实测 CPUs=4、LAPIC=0xFEE00000、IOAPIC=1）。待续：32 位侧 PAE（PFN 数据库/direct-map/highmem/bounce buffer）；64 位桌面/窗口/任务栏/键鼠输入（帧缓冲 LFB 出字已通，1.56）；进程独立地址空间隔离。（1.59 已落地：堆前驱反向 + 后继双向物理相邻合并、`mm_heap_stats()` 已分配字节/已用块/空闲块碎片统计。）
- 第 5 步 9.1 SMP：🟡 **AP 唤醒已打通（2026-12-21）**，多核调度/IPI/中断派发仍待做。已落地：`lapic.c`（MMIO 寄存器/EOI/SVR/ICR IPI 投递 INIT/SIPI）、`trampoline.asm`（低内存 0x8000，实→保护→长模式，复用 BSP 页表，BSP 填充 per-AP 栈顶与入口指针槽位）、`smp.c`（遍历 ACPI CPU，跳过 BSP，发 INIT→SIPI×2，`ap_ready` 在线计数有界等待）。**1.54 续作**：① 每核私有区 `struct percpu`（按初始 APIC id 索引），BSP/AP 经 MSR `IA32_GS_BASE=0xC0000101` 置 `%gs` 基址，`this_cpu()` 回读；BSP 侧自检 `gs_apic=0` 通过；② 基础 irqsave 自旋锁 `smp_lock/smp_unlock`（`cli` + `xchg` 自旋，解锁 `sti`，未支持嵌套）；③ AP 入口补调 `lapic_init()` 使能自身 LAPIC SVR/TPR。**1.55 续作**：C 侧重建扁平 GDT，为每核构建 16 字节 64 位 TSS 描述符（`struct tss64`：RSP0/RSP1/RSP2 + IST1–7），BSP/AP 分别 `lgdt` 后 `ltr`；BSP RSP0=0x200000，AP RSP0=各自 16KiB 堆栈顶；每核另分配 16KiB IST1 专用故障栈，`#DF`（向量 8）IDT 门切到 IST1。排查修掉两处根因：`gdtr` 伪描述符缺 `#pragma pack` 导致基址被对齐填充挤偏；TSS 访问字节误用 0x99（S=1）应为 0x89（S=0 系统段、type=0x9 可用 64 位 TSS）。**实测**：QEMU `-smp 4`，三块 AP 全部进入 `ap_entry()` 并计数到 3（`SMP: 3 AP online (expected 3)`），`kernel alive`，稳定约 20s 无二次复位、无 panic。**1.58 续作（IPI 骨架，活探测未开）**：① 固定向量定义 `LAPIC_VEC_RESCHED=0x80`（重调度提示）/ `LAPIC_VEC_TLB=0x81`（TLB shootdown），IDT 分发改为向量 `≥0x80` 走 `apic_irq_handler()`（记账 `percpu.ipi_count` 后 `lapic_eoi()`），不再误入异常停机路径；② `smp_broadcast_resched()` 向除 BSP 外所有在线 AP 发重调度 IPI；③ 每核私有区加 `ipi_count` 计数位。**1.60 已打通活闭环**：AP 入口显式 `lidt` 共享 IDT（AP 复位 IDTR base=0、不继承 BSP IDTR），`cpu_idle()`（sti/hlt）空闲；BSP 在线后发 `LAPIC_VEC_RESCHED` IPI 回环，读回各 AP `percpu.ipi_count=1`，全路径 ICR→LAPIC→IDT→handler→EOI 验证通过，QEMU `-smp 4` 20s 无二次复位/exception。根因修复：① AP 必须自行重载共享 IDT；② `cpu_halt()` 的 `cli` 会在 AP 空闲循环里屏蔽中断，改 sti/hlt；③ IPI 边沿触发（去掉 level/trigger 位）。**1.63 已落调度上下文切换桩**：`asm64.asm` 新增 `task_switch(prev,next)`，保存 `rbx/rbp/rsi/rdi/r12~r15`、写回 prev 栈顶、加载 next 栈顶后恢复；`sched.c` 补 `current[cpu]` 当前任务、`sched_bind_current`、`sched_switch_to`、`sched_yield`，`sched_create_task` 分配 16KiB 私有栈并构造初始帧（栈顶依次压入 entry 与八个被保存寄存器槽）；`kmain.c` 绑定 BSP main task、创建 worker 内核线程，主循环 `pick_next` 取就绪任务并切换。实测 worker 入口被进入，`worker tick 1~5` 多轮往返切换正确，无 EXCEPTION/FAULT/TRIPLE，20s 长稳无二次复位。
  - **已解卡点（根因）**：原 trampoline 把 `serial_putc` 声明为 `[bits 16]` 过程，却被 bits32/bits64 段跨段 `call`；跨段 call/ret 编码错位，返回地址变垃圾，AP 在实→保护远跳转后 GPF（IP=0x3）→ 双故障 → 三重置。修复：① 去掉跨段串口过程，串口输出不再经过程调用；② 真实模式 `DS/ES/SS=0`（不再 = CS），让含 0x8000 基址的绝对镜像位移直接对应物理地址；③ `pm_entry` 显式 `mov esp,0x7c00`。
  - **遗留（下一批 SMP）**：① ~~AP 中断/IPI 活闭环~~ ✅ 已打通（1.60）：固定向量 0x80/0x81 与 IDT 分发、handler/EOI、`ipi_count` 记账；AP 入口显式 `lidt` 共享 IDT（复位 IDTR base=0）、`cpu_idle()` sti/hlt 空闲，BSP 在线后 ping 回环实测各 AP `ipi_count=1`，ICR→LAPIC→IDT→handler→EOI 全路径验证，20s 无二次复位；② 分核调度、IPI 调度间中断 + TLB shootdown（1.61 已落 0x81 单页远端 `invlpg` 骨架：percpu 槽传 vaddr、handler 远端 invalidate + 记账、回环验证；1.62 已落调度骨架：任务描述符 + per-CPU 运行队列 + idle 兜底 + pick-next；**1.63 已落上下文切换桩 + 可调度内核线程**：`task_switch` 保存/恢复通用寄存器与内核栈，`sched_create_task` 构造私有栈初始帧，worker 线程与 BSP 主线程往返切换回环验证通过；待续：跨核迁移、0x80 重调度 IPI 与调度联动、批量页表项 shootdown 列表、跨核页表切换）；**拓扑解析**：按 ACPI MADT/APIC ID 层级区分包/物理核/SMT 线程，标识大小核（P/E 核），调度识别 SMT 兄弟错开与大小核异构（E 核不抢 P 核高优任务）；32 位与 64 位都要落地（**1.59** 已在 MADT 记录每 CPU 的 ACPI processor id/flags，预留 `package/core/smt` 层级与兄弟关系槽位，尚未做 APIC ID → 层级映射）；自旋锁基础版已落地，待补嵌套/递归与等待队列；③ 每核栈/CPU 编号的清理与校验；IST1 故障栈已为每核分配（`#DF` 切 IST1），其余 IST2–7 暂留空，将来按 NMI/#MC/#GP 等故障再分配专用栈。第一版 AP 只跑无 UI 的活，图形栈绑 BSP。
- 第 6 步 图形/音频底座：⬜ 待续（显示框架 `video.c`、声卡 `sound.c` 已有雏形，待抽象层与 DMA 环形缓冲补齐）。

> 上述底座完成后，再推进 #75 跨平台兼容（PE→ELF→APK）、#54 mstsc/RDP、#41 SMB Write、#43 SSH 加密通道等上层与互通项。

---

## 二、架构基线（稳定，不要乱动）

- **DWM 合成**：`dwm.exe`（ring3）用 `api_dwm_attach(0,0)` 挂内核预留堆；内核 `dwm_commit()` 往环形缓冲写 `struct DWMCMD`；dwm 执行 17 条命令（NOP/FILL/PIXEL/HLINE/LINE/RECT/ROUND/CIRCLE/ELLIPSE/POLY/GRADV/TEXT/PRESENT/WALLPAPER/MARK/SETMODE/TITLE）。
- **唯一写显存出口**：`dwm_api_present()`（按行 memcpy，`pitch = scrnx*4`，末尾 `svga_flush`）。
- **刷新路由**：`sheet_refreshsub()` 在 `dwm_active()` 时 early-return 调 `dwm_present()`。
- **窗口外框**由 dwm 的 `draw_chrome()` 画，内核用 `DWMC_TITLE` 下发标题与激活态。
- 常量：`DWM_MAGIC 0x44574D44`、`DWM_VERSION 0x0102`、`DWM_NSURF 96`、`DWM_TEXTMAX 60`、`DWM_MAXRECT 64`。
- 堆内布局（1.37 新，`dwm_proto.h`）：`HDR 0x00000` / `HANKAKU 0x2000`(4096B) / `FONTIDX 0x3000`(全量索引 n×4) / `FONTGLY 0x19000`(全量字模 n×32) / `ARENA 0xC4000`（表面池起始）；旧 `CNKEY/CNDATA/HZK` 偏移已废弃。系统调用 `edx=33..38`。

---

## 三、已完成（当前镜像可验收）

| 模块 | 内容 | 怎么验 |
|---|---|---|
| 启动链路 | 开机画面 Alpha 1.37 → 登录 → 桌面（32 图标/任务栏/时钟/水印） | 跑 `run.bat` |
| 登录前置强制 | 桌面图标/任务栏由 `g_logon_done` 门控，未登录不生成；登录窗口 `MSG_CLOSE` 忽略，不能关窗绕过；实测开机即全屏登录、无后台任务栏/图标泄漏 | 开机看登录屏 |
| 三合一电源对话框 | 开始菜单仅单个「关机..」入口，点击先关菜单、全屏压暗弹出居中面板，内含 **关机 / 重启 / 注销** 三按钮，分别走 `kernel_shutdown`/`kernel_reboot`/`user_logoff`；面板加高后三按钮完整不裁切；注销实测可退回登录屏 | 开始菜单 → 关机.. |
| 键盘消息路由 | 已核实 OS 投递链路正常：`a`/`ret` 均投递到焦点任务并成功登录；此前"回车不到达"是 QEMU 测试脚本 `sendkey` 键名误用 `Return`，正确为 `ret`（非内核缺陷） | 串口 `K:`/`LM:` 日志 |
| 全屏遮罩无标题栏 | 登录、电源对话框打 `SHTF_NOCHROME(0x800)` 标志：dwm 不画标题栏与最小化/最大化/关闭按钮，切换焦点后也不复现；遮罩片 `slide(0,0)` 全屏覆盖，不再露出左侧图标列与任务栏 | 登录屏 / 电源对话框截图 |
| DWM 合成器 | 独立 `dwm.exe` 在线，接管界面绘制 | 串口出现 `DWM: compositor online` |
| 窗口外框 | 渐变标题栏 + 圆角 + `− □ ×` | 开任意窗口 |
| 窗口拖动 | 跟手移动、无残影、桌面不花 | 双击"我的电脑"拖标题栏 |
| 窗口关闭 | 批处理 + 外扩 24px 局部刷新，不闪 | 点 `×` |
| 任务栏 | 按钮随窗口出现/切换，四向可停靠 | 开窗后看任务栏 |
| 文件管理器 | `C:`/`D:` 驱动器列表、文件列表（名称/大小/类型）、状态栏计数 | 开"我的电脑" |
| 控制台 | 能开、能敲命令；长输出 `dir`/`help` 不再错位；**↑↓ 回溯历史命令**；滚动后多次输入不花屏；提示符 `c:\system>` + 1px 下划线光标；右侧垂直滚动条（键盘 ↑↓ + 鼠标滚轮，控件进 uilib） | 开始菜单 → 命令行 |
| 右键菜单 | 文件右键"属性 / 重命名"中文，已实机核对外观 | 桌面/文件右键 |
| 任务管理器 D1 进程 | PID/PPID/名称/优先级/状态/类型/命令行；核心进程 `◆` 标记 + 内核 `PROTECTED` 位，选中核心时"结束任务"置灰 | 开任务管理器 → 进程页 |
| 任务管理器 D2 性能 | CPU 占用曲线、物理内存、磁盘占用与读写速率、网络收发速率 | 性能页 |
| 任务管理器 D3 高级 | 启动项/服务列表（可启停）、用户会话；进程平铺 + 父 PID + 命令行（树形缩进未做，见遗留） | 启动/用户页 |
| 进程树父进程链 | `TASK` 加 `parent/parent_pid/cmd[64]`；开窗、dwm、控制台、pe_exec 各路径填父 PID 与命令行；`task_set_cmdline()` 辅助 | 进程页 PPID/Command 列 |
| 设备管理器五项 + SPD | CPU 型号 / 频率 / 缓存 / 显卡 / 硬盘；SPD 内存通道（SMBus + EE1004，QEMU 无 EEPROM 兜底虚拟内存） | 设备管理器 |
| 全量点阵字库（#71） | GB18030 双字节 21,896 字，`GBF1` 索引（码点+字形序号）；内核 `cn.c` 二分查询、`proto.h` 重排字模区、内核灌 dwm 堆、`dwm.exe` `glyph_cn` 接新索引；桌面/任务管理器中文实机无乱码 | 代码 `cn.c`/`spd.c`/`uilib.c`/`uiscroll.c`；数据 `assets/GB18030.FNT` |
| uilib 控件库（第一批） | 按钮 `UI_BUTTON`（init/draw/hit，普通/热/禁用三态）、单行编辑 `UI_EDIT`（光标/插入/退格/Del/左右/Home/End/像素光标）、滚动条交互补全（thumb 几何 + 命中细分）；任务管理器按钮已全部接入 uilib | 代码 `uilib.c`/`uiscroll.c` |
| uilib 控件库（第二批，#67） | 复选框 `UI_CHECK`（init/draw/hit/切换）、进度条 `UI_PROG`（init/set/draw）、单选列表 `UI_LIST`（init/sel/hit/draw）、文本剪贴板 `ui_clip_set/get`；供内置应用复用 | 代码 `uilib.c`/`bootpack.h` |
| uilib 控件库（第三批，#67） | 库按职责拆分多文件：`uilib.c` 基础批、`uilib2.c` 表单批、`uilib3.c` 视图批、`uilib4.c` 框体/弹层批。本批落地 `uilib2.c`：单选按钮 `UI_RADIO`（init/draw/hit/select，组内互斥由宿主清同组兄弟）、静态标签 `UI_STATIC`（左/中/右对齐、可选凹陷框）、分组框 `UI_GROUP`（标题边框）；完整控件矩阵见附录 H | 代码 `uilib2.c`/`bootpack.h` |
| 扫雷（#66，首个内置应用） | 初级 9×9/10、中级 16×16/40、高级 30×16/99；左键挖开、右键插旗、已开数字 chord 快速展开、首击安全（后布雷）、剩余雷数 + 笑脸重开；**终局：踩雷后红底展示全部地雷、错误旗标划叉、爆炸格红底；胜利墨镜笑脸判定**；开始菜单-扫雷实测开窗、挖雷展开成簇、数字分色正常 | 代码 `winmine.c`；计时仅在收到消息时刷新（见遗留） |
| 记事本（#64，第二个内置应用） | 菜单 新建 / 打开 / 保存；多行可编辑文本，退格/删除/左右/Home/End/回车，字符计数；文件固定读写 `NOTES.TXT`，走既有 `f32_readname`/`f32_delete`/`f32_create`；开始菜单-记事本实测开窗、键入、编辑正常 | 代码 `note.c`；打开/保存的重启后持久化待复测；尚无文件选择对话框、未接中文输入法（部分完成） |
| 计算器（P2，第三个内置应用） | 整数四则运算 `+ - * /`、等号、清空 C、正负号 ±、退格、小数点占位；开始菜单-计算器实测开窗、数字键入正常 | 代码 `calc.c`；测试鼠标坐标偏移致按钮未稳定命中，运算结果待校准复测；键盘 `+`/`=` 测试脚本未送达；暂不支持浮点/括号/百分号（部分完成） |
| 内存 256MB | `-m 256` 正常跑 | `run.bat` 默认 |
| 文件系统 | FAT32 + LFN；`c:\system\`、`c:\userfolder\`、`desktop` 目录约定 | 资源管理器 |
| 网络 | SMB2 协商/会话/Type3/TreeConnect/Create 已通 | 需 192.168.2.50 环境自测 |
| 驱动框架 | PCI 枚举 + ID 匹配表 + 驱动登记 | 设备管理器 |
| **SMP 多核地基（32 位）** | ACPI MADT 枚举（memtest 前解析）、LAPIC 接管、4096B 实模式→保护模式 trampoline、INIT/SIPI 唤醒 AP、per-CPU 表 + AP 私有栈、IPI 0x80/0x81/0xFF、cli+xchg 自旋锁；**1.66 续作：每核 TSS+`ltr`、IPI 0x82 跨核函数调用、`smp_parallel()` 并行归约（四核实测 3.8x）、AP 内核线程调度骨架（上下文切换 + per-CPU 就绪队列）**；`-smp 4` 实测 4 核全 online、IPI/TLB/跨核调用/线程自测全过，桌面/登录屏正常 | QEMU monitor `xp /32xw 0x8000`：ONLINE=4、IPI_OK=3；`run.bat` 已带 `-smp 4` |

---

## 四、未完成

### P0 · 回归（已清）

**8.5 控制台长输出错位** —— ✅ 已修（Alpha 1.37 实机回归通过）。

- 修复要点：逐字符回退绘制；`cur_y` 按窗口 `bysize` 现算并夹紧；`cons_putrun` 加越界守卫；重绘历史行时先存/恢复光标坐标，不再污染 `cur_x/cur_y`；翻到历史再输入前先回实时尾部。
- 复测：`dir`/`help` 填满一屏、多次 ↑↓ 回溯 + 输入，界面无错位、无花屏。

### P1 · UI 收尾（改动小、见效快）

| 编号 | 需求 | 要点 | 状态 |
|---|---|---|---|
| 8.2 | 文件右键菜单两项英文 | 代码已改（`ui.c`：`Properties`→属性、`Rename`→重命名、窗口标题→属性），已实机核对菜单外观 | ✅ 完成 |
| 8.3 | 桌面右键菜单有乱码项；"显示设置"打开成控制面板 | ① 乱码硬编码字面量已换为 `L_DI_CP` 宏；② "显示设置"项(ID 6) 改指 `ui_open_disp()`（dispset.c），"控制面板"(ID 10) 指 `ui_open_panel()` | ✅ 完成（实机核对菜单无乱码） |
| 8.4 | 文件"属性"对话框全英文 → 中文 + Windows 版式 | 已中文化：类型/位置/大小/占用空间/创建/修改/访问、只读/隐藏/系统/存档、`应用/取消/确定`；大小千分位 + 中文单位、日期 `年/月/日 时:分:秒` 格式；「打开方式」行 + 32×32 文件类型大图标（`pr_big_icon`）。**多标签页已上**：常规（原属性行/图标/属性复选框）、安全（组或用户名 + 权限只读示例）、详细信息（类型/位置/大小/版本/描述/日期），标签可点击切换。**仍未做**：`更改(C)...`/`高级(D)...` 按钮实际动作；标签页尚未在登录后实机点测（测试脚本鼠标纵向坐标有偏移，见卡点） | 🟡 部分完成 |
| 8.6.1 | 控制台改名**命令提示符** | 标题/任务栏/开始菜单/桌面图标四处均改 `命令提示符`（WIN_CONS/TB_CONS/DI_CONS）；`c:\system\cmd.exe` 文件名与参数未动 | ✅ 完成（桌面图标已实机核对） |
| 8.6.3 | 控制台右侧垂直滚动条 | 历史行缓冲 + 视口滚动重铺；键盘 ↑↓ + 鼠标滚轮；组件沉淀进 uilib | ✅ 完成（滚轮在 QEMU 默认 PS/2 鼠标下不发事件，本机不可测） |

### P2 · 窗口能力

**8.6.2 所有窗口支持拖边缘缩放**（🟡 大部分完成：右 / 下 / 右下角、左 / 左下角、上边 / 上左 / 上右角共 8 方向已命中并重建 buffer；最小尺寸按"不小于原启动尺寸 + 绝对下限 200×100"夹紧；待补：按窗口类别区分的最小尺寸表；缩放后沿 `make_window8` 重画 chrome）

- 边框 4~6px、四角 12×12px 命中；8 方向；`sheet` buffer 按新尺寸重建；每类窗口有最小尺寸。
- **尺寸变化后必须重新下发 dwm 的 chrome**（`DWMC_TITLE` + 边框），否则外框与内容错位。
- 本轮（1.38）补：上边 `rz_dir=8`、上左 `12`、上右 `9`；拖动时按反向边滑动窗口并夹紧最小高度；`gui_resize` 加原尺寸地板（不缩到启动大小以下）。

### P3 · 架构级（按顺序）

| 编号 | 需求 | 核心难点 | 顺序 |
|---|---|---|---|
| 9.2 | 32 位吃满内存，64 位支持最大内存 | 32 位需 **PAE**（物理上限 64GB / 2^36）：`memman` 换 PFN 数据库、内核不能再假设"物理=虚拟"（direct-map 窗口 + highmem 临时映射）、IDE DMA 加 bounce buffer。64 位需 long mode + 4 级页表（物理 52 位），**最大隐性工作量是把 `(int) sht` 这类"指针塞 int"清账** | 先 9.2 |
| 9.1 | 多核 SMP（32/64 位均强制，含超线程/大小核） | ACPI MADT → 拓扑解析（包/核/SMT 线程、P/E 核标识）→ LAPIC/IOAPIC 接管（关 8259A）→ trampoline + INIT/SIPI → 每核 TSS/`%gs` 私有区 → 自旋锁（含 irqsave）→ 分核调度（识别 SMT 兄弟与大小核异构）+ IPI + TLB shootdown。**第一版只让 AP 跑无 UI 的活，图形栈绑 BSP** | 在 9.2 之后 |
| 76 | **固态硬盘（SSD）特性读写优化** | 介质识别（ATA Rotation Rate=0 / NVMe）、4K 对齐与写放大控制、读写合并 + 顺序预读、回写缓存 + 刷脏、TRIM/UNMAP 回收；远期磨损均衡。依赖 #52 驱动 IRP 与 ATA/IDE/NVMe 通路，衔接 9.2 DMA bounce buffer；SSD 上不做碎片整理 | 依赖 #52，存储通路接通后 |
| 8.1 | 支持 Windows `mstsc` | TPKT/X.224 → MCS + **PER 编码**（最麻烦）→ RC4/RSA 安全层 → Capacity → 授权 → Bitmap Update（先 RAW 分块）→ FastPath Input。三步：协商通 → 出画面 → 能操作 | 可并行 |
| — | VMware SVGA II 驱动（#32 花屏彻底修） | 需 VMware 实机抓寄存器状态 | 等环境 |
| 9.3 | 兼容 **Windows 应用 / Linux 应用 / 手机 APK** | ① Windows：PE/EXE/DLL 兼容层（补段/重定位/导入表/资源解析，Win32 API 转发子集，类 Wine 思路但不复刻代码）；② Linux：ELF 加载 + 动态链接 + Linux syscall ABI 翻译到本系统调用；③ APK：ART/Dalvik 字节码兼容层（或容器/模拟器），解析 dex/资源/manifest，对接权限、Activity 生命周期与图形/音频/文件通路。前置：独立进程模型 #57、PE 闭环 #40、64 位/SMP、图形与音频子系统。分阶段：先原生 PE 跑通简单 Win32 程序 → ELF → APK | 基础内核完成后，远期架构目标 |

> **9.1 进度（2026-12-22，32 位 Alpha 1.66 续作）**：每核 TSS + `ltr`（TR 0x15E8/0x15F0/0x15F8）、IPI 0x82 跨核函数调用、`smp_parallel` 并行归约（1MB 块四核 3.8x、结果与单核逐位一致）、AP 内核线程调度骨架（上下文切换 + 每核就绪队列，3 线程自测通过）**已落地**。后续 1.67~1.69 继续补齐：CPUID 拓扑枚举 + 全局工作队列（1.67）、全局内核锁分层 + per-CPU 运行队列/工作窃取 + 大小核识别（1.68）、每核 LAPIC timer + 抢占式时间片（1.69，`PR_OK=1 / PR_SLICES=4`）。剩余：任务级分核调度（把 `sched.c`/`taskctl` 接上线程层）、PAE/分页后的 TLB shootdown、IOAPIC 中断派发、大小核调度策略、FPU/SSE 现场保存。
>
> **9.1 进度（2026-12-22，32 位 Alpha 1.65）**：ACPI MADT → LAPIC → trampoline/INIT/SIPI → per-CPU 表 → IPI → 自旋锁 **已全部打通**，4 核实测在线且 IPI 回环通过（诊断槽 ONLINE=4/IPI_OK=3/TLB_OK=3）。**剩余**：每核 TSS/`ltr`、分核调度（per-CPU 运行队列 + 跨核唤醒）、分页落地后的 TLB shootdown 实装、MADT 拓扑层级（SMT/大小核）解析。64 位线对应进度见 1.60~1.64 与上方 64 位小节（其卡点仍是「多 AP 下最后一个唤醒的核首次 IPI 失败」）。

---

## 五、卡点：拖动只有 ~42 帧（结论已测死）

- 实测：空闲 `dwm_sync()` 约 55~60 万周期（≈0.2ms）；**拖动时约 2,950 万周期 ≈ 10ms，正好一个 timer tick**。
- 结论：**每次 Present 都被调度节拍锁死**。像素量不是瓶颈（一次滑动仅 2.8 万像素 / 112KB）。
- 三次失败尝试（**别再试**）：① `task_run+task_switch()` → 启动卡死在开机画面；② 加 `dwm_live_on()` 门控 → 登录后只画 3 行图标、任务栏消失；③ 内核 `task_sleep` 让出 + dwm 入睡前 `task_run` 唤醒 → 同 ②。
- 根因：`dwm_sync()` 在 `sheet_refresh`/`dwm_batch`/GDI 批次**内部**被调用，中途让出打乱批次状态。
- 正解：① 给 `mtask.c` 加协程原语 `task_yield_to(struct TASK *t)`（只切上下文与 `now_lv`，不碰 `flags`/`lv_change`）；② 只在**批次外**让出，或把"提交→确认"拆成跨两圈主循环的异步两段式；③ 保留 600 tick 超时 + `dwm_fallback` 兜底。

---

## 六、已知缺陷（别当成新 bug）

1. 桌面图标文字/控制台字形 1~2px 叠影（`putfonts8_asc` 字模偏移）。
2. ~~桌面右键菜单有一个 `??????` 乱码项（= 8.3）~~ ✅ 已修。
3. ~~文件"属性"对话框全英文（= 8.4）~~ 🟡 标签/格式/按钮已中文化，常规/安全/详细信息多标签页已上（1.42）；`更改(C)`/`高级(D)` 按钮动作待补，标签页待登录后实机点测。
4. ~~控制台长输出错位（= 8.5）~~ ✅ 已修（Alpha 1.37）。
5. 开窗时点任务栏会闪/偶尔消失：已定位为合成中间态，**关窗路径已修，开窗路径未修**。
6. 进程树当前平铺 + PPID 列，未按父 PID 递归缩进成树形层级；PE `.exe` 仍在控制台任务内切换执行，未独立成进程（属进程隔离 #57）。
7. D1 进程页缺 CPU%、工作集/峰值、线程数、句柄数等内核记账字段，当前未硬造数字。
8. 扫雷（#66）计时仅在收到鼠标/键盘消息时刷新，无应用级定时器；踩雷后已展示全部地雷 + 错误旗标划叉 + 爆炸格红底（1.39），但翻格动画、音效未做；仍是内核内联任务，非独立 PE 进程。
9. 电源管理（1.40/1.41）：关机/重启提示文字已用 `g_power_lock` 冻结合成避免被覆盖；ACPI PM1a 写 `SLP_TYP=5|SLP_EN`，**尚未解析 FADT**（PM1a_CNT_BLK 地址与 SLP_TYP 取值应取自 FADT），真机/不同 QEMU 机型的真正掉电仍需核对；重启走 8042 复位。三合一对话框已在登录后实机点测（注销退回登录正常）。
10. 登录界面文字错位与缺陷 1 同源（字形 1~2px 叠影），本轮未单独修。键盘投递链路已核实正常（见已完成表），此前"回车不到达"为测试脚本键名问题；真实关机/重启的 ACPI 掉电闭环仍待 FADT 解析后核对。
11. **测试脚本鼠标坐标偏移**（非内核缺陷）：`E:\OSDev\test\` 的 `cm2.py`/`rclick.py` 用相对 `mouse_move` 归零再 1:1 累加，实测点击落点纵向比预期偏大约一行菜单项（右键菜单项误点到下一行）；下一轮点测内置应用/对话框前，应先校准鼠标绝对坐标或改用 QEMU 绝对鼠标协议，否则点哪个菜单都可能错位。
12. ~~**普通窗口缺标题栏**~~ ✅ 已修（Alpha 1.57）。根因：DWM 模式下标题栏由 `draw_chrome` 画进与应用共享的同一表面，`calc.c` 开局整窗 `boxfill8(0,0..W-1,H-1)` 把渐变/图标/三按钮一起盖掉，之后无重绘补画。修复：`calc.c` 背景填充改为从标题栏条带（y=0..21）下方开始，读数黑框同步下移到 y=28..60 避开 chrome。已核对 NOCHROME 仅出现在 user.c:721（登录）、user.c:1432（电源），其余窗口未继承。
13. **计算器结果错误**（calc.c，🟡 部分加固）：例 10000×3333 结果异常（应 33,330,000）。本轮代码复核状态机链路（`cc_op/cc_eq/cc_exec`）：该乘积在 32 位 int 内不溢出，解析路径已加固——`cc_parse` 跳过 '.' 等非数字位，避免非数字位污染累加值；实测异常很可能叠加缺陷 #11 的鼠标坐标偏移误点相邻按钮。**仍待**鼠标校准后实机复算核对；acc/操作数仍为 32 位 int，未上 64 位（gas2nask 不支持 `unsigned long long`，见「七」）。
14. ~~**记事本保存提前置“已保存”**~~ ✅ 已修（Alpha 1.57）：`filedlg.c` 增加写回/读取结果返回（`fd_get_result()`：-1 进行中 / 0 取消或失败 / 1 成功），`fd_do_open`/`fd_do_save` 回传成功与否；`note.c` 去掉打开对话框即置“已保存”，改为轮询结果、写回成功后才置“已保存”，取消/失败回退“新建”，不再冒充已保存。**仍待复测**：对话框是否真正弹出并前置、`fd_name` 默认 NOTES.TXT 是否可写、写完重启后是否持久化（受缺陷 #11 鼠标偏移阻塞，待校准后实机核对）。
15. **右下角拉伸严重卡顿 / 花屏 / 延迟**（8.6.2 回归）：`gui_resize`(bootpack.c:3750) 重建 buffer 后拷贝内容、`make_window8` 重画 chrome，再向任务发 0x2003。花屏/错位疑似：① 拷贝区域 `cw/ch` 与新尺寸错位；② 缩放后 dwm chrome 未重新下发；③ 拖动路径在批次内让出（见「五」42 帧卡点）。需实机拖右下角复测并核对 buffer 拷贝与 chrome 重画。

---

## 七、踩坑与禁区

**工具链**
- `gas2nask` **不认 `rdtsc`**，也**不支持 64 位**（`unsigned long long` → `.quad` → 链接失败）。rdtsc 只能写在 `.nas` 里手写字节（`DB 0x0f,0x31`）。
- `.nas` 新增函数**必须** `GLOBAL _名字`；改过 `.nas` 先删 `naskfunc.obj` 强制重编。

**源文件编码（最容易出事）**
- `haribote/*.c` 是 **GBK/CP932**。**绝不要**用 PowerShell `Get-Content -Raw` / `Set-Content` 改，会把中文写成 UTF-8 乱码。
- 正确做法：Python `io.open(..., encoding="gbk", errors="surrogateescape", newline="")`，读后 `replace("\r\n","\n")`，写回 `replace("\n","\r\n")`；要写中文字符串时脚本用 `\uXXXX` 转义。

**内存 / 调度**
- `memman` 是"4KB 记账 + 恒等映射"，大内存（PAE）前必须换 PFN 数据库。
- 调度器是协作式 + 10ms tick，**不要在批次内让出 CPU**（见「五」）。
- 开 IRQ12（`0xA8` + 配置字节 bit1）会与主循环轮询抢 8042 字节流 → 指针乱跳，**已放弃**；只轮询、一次最多取 32 字节。
- `io_hlt()` 替 `task_sleep(task_a)` 会让 logon 任务饿死 → 停在"欢迎"，**已放弃**。

**调试成本**
- 串口输出极贵（115200 波特，一行 ≈8.7ms）。**任何 `dwm_dump_layers()` 探针都会把 cyc 从 54 万抬到 490 万~4500 万**，带 dump 测的 fps 全部作废。

---

## 八、测试手册

```powershell
Start-Process -FilePath 'D:\Program Files\qemu\qemu-system-i386.exe' -ArgumentList `
 '-L','"D:\Program Files\qemu"','-m','256','-hda','myos.img','-boot','c','-vga','std',`
 '-display','none','-serial','file:com1.log','-monitor','tcp:127.0.0.1:5555,server,nowait' -WindowStyle Hidden
```

| 脚本（`E:\OSDev\test`） | 用法 | 说明 |
|---|---|---|
| `shot.py` | `shot.py <秒> <前缀>` | 定时截图 |
| `key.py` | `key.py ret 6 p1` | 发按键（`ret`、`d`、`i`、`r`…） |
| `cm2.py` | `cm2.py dblclick 60 62 x` / `drag 200 74 x 14 9` | **无 dump 版**鼠标：撞角归零 + 1:1 绝对定位，可点/双击/拖 |
| `mv.py` / `dragwin.py` | — | 老版，**依赖 `dwm_dump_layers` 的 `L1 off=` 行**；dump 移除后静默跳过点击（表现为"点了没反应"），复测前须临时插回 |

桌面图标坐标（1280×720）：第 1 行 y≈40、第 2 行 y≈140、第 3 行 y≈240，往下每行 +100；`(60,62)` 我的电脑、`(156,215)` 控制台是验证过的有效点。

---

## 九、关键文件索引

| 文件 | 职责 |
|---|---|
| `haribote/dwm.c` | DWM 内核侧：环形缓冲、17 命令、`dwm_sync`、`dwm_api_present`、`dwm_busy`、`dwm_dump_layers` |
| `haribote/sheet.c` | 图层：`sheet_refreshsub`（路由到 dwm）、`sheet_slide`（差集刷新，已批处理）、`sheet_free` |
| `haribote/bootpack.c` | 主循环：`dwm_poll` → tick 门控 `sheet_slide` → present → 输入/菜单分发；`close_guiwin`、`desktop_draw`、`wall_fill_rect`；kernel/console 任务填父 PID 与命令行 |
| `haribote/console.c` | 控制台：提示符 `c:\system>` + 下划线光标、历史命令环（↑↓）、历史行缓冲与滚动；输入行走 uilib `UI_EDIT`；滚动条走 `uiscroll.c` |
| `haribote/mtask.c` | 任务：`task_run/task_sleep/task_switch/task_switchsub`（改前先读「五」）；`TASK` 父进程 `parent/parent_pid`、命令行 `cmd[64]`、`task_set_cmdline()`、`task_is_protected()`（PROTECTED 位 + 名字兜底） |
| `haribote/uilib.c` | 基础批可复用控件：`UI_BUTTON`（三态/命中/居中文本）、`UI_EDIT`（插入/退格/Del/左右/Home/End/像素光标定位）、`UI_CHECK`、`UI_PROG`、`UI_LIST`、文本剪贴板 |
| `haribote/uilib2.c` | 表单批控件：`UI_RADIO` 单选、`UI_STATIC` 静态标签、`UI_GROUP` 分组框、`UI_COMBO` 组合框、`UI_MEDIT` 多行编辑、`UI_HSCROLL` 水平滚动条 |
| `haribote/uilib3.c` | 视图批控件：`UI_LISTVIEW` 多列列表视图、`UI_TREE` 树、`UI_TAB` 标签页、`UI_CHECKLIST` 复选列表、`UI_SPLIT` 分隔条 |
| `haribote/uilib4.c` | 框体/弹层批控件：`UI_MSGBOX` 消息框、`UI_STATUSBAR` 状态栏、`UI_TOOLBAR` 工具栏、`UI_TOOLTIP` 提示、`UI_TRACKBAR` 滑块、`UI_UPDOWN` 微调、`UI_PICTURE` 图片框、`UI_PROPGRID` 属性网格、`UI_TRAY` 托盘、`UI_TIMER` 定时器 |
| `haribote/uiscroll.c` | 垂直滚动条：thumb 几何、拖拽位置换算、命中细分 UP/DN/UPTRK/THUMB/DNTRK |
| `haribote/cn.c` | 全量字库（#71）：读 `GB18030.FNT` 解析 `GBF1` 索引、码点二分查询；优先全量 → 内嵌 cnf 子集 → 旧 HZK16 区位兜底；中英混排绘制 `putcn8_asc` |
| `haribote/spd.c` | SPD 内存：枚举 PCI class `0x0C05` SMBus，读 EE1004 部件号/厂商 JEDEC ID/类型；无 EEPROM 兜底 `virtual memory` |
| `haribote/tm2.c` | 任务管理器：D1 进程页（七列 PID/PPID/名称/优先级/状态/类型/Command，◆ 核心标记、结束按钮置灰）、D2 性能页、D3 启动/服务/会话；按钮全部接 uilib |
| `haribote/mouse.c` | 鼠标：`enable_mouse`（只轮询）、`mouse_decode` phase0 重同步 |
| `haribote/ui.c` | 文件管理器 + 右键菜单（属性/重命名中文）+ 属性对话框（8.4 版式待补）；`gui_open` 记父进程与命令行 |
| `haribote/ui2.c` / `menu.c` / `dispset.c` | 桌面菜单、开始菜单、显示设置 |
| `dwm/` | 合成器应用源码 |

---

## 十、版本演进

| 版本 | 内容 |
|---|---|
| 1.27 | SMB2 全链打通，SMB Read 修复 |
| 1.30 | 任务栏四向、文件管理器、驱动登记框架、鼠标 API |
| 1.33 | `g_demo=0` 真实登录、LFN、离线文档（SDK / 后缀约定） |
| 1.34 | DWM 合成架构落地（`dwm.exe` + 17 命令 + 每帧一次 Present）、`sheet_slide` 差集刷新、关窗不闪、控制台整行绘制（**有回归，见 8.5**）、rdtsc 每帧耗时量化 |
| **1.37** | 控制台回归修复（长输出错位/历史命令/滚动条/提示符）；第一批 uilib 控件（按钮/编辑/滚动条）；任务管理器 D1 进程页 + 内核 PROTECTED 核心进程保护、D2 性能页、D3 启动/服务/会话；进程树父 PID + 命令行；设备管理器 CPU/频率/缓存/显卡/硬盘五项；SPD 内存通道（SMBus + EE1004，QEMU 兜底虚拟内存）；**GB18030 全量点阵字库（21,896 字）+ 码点索引接线** |
| **1.38** | 窗口 8 方向边缘缩放补全（上边/上左/上右）+ 原尺寸地板最小尺寸；第二批 uilib 控件（复选框/进度条/单选列表/剪贴板）；首个内置应用扫雷 `winmine.c`（三档难度/挖开/插旗/chord/首击安全/笑脸重开），开始菜单实测开窗挖雷成簇；属性对话框补 32×32 大图标 + 更改(C)/高级(D) 按钮 |
| **1.39** | 扫雷终局完善：踩雷后红底铺开全部地雷、错误旗标红色划叉、爆炸格红底；胜利墨镜笑脸判定。内核编译通过、QEMU 启动进桌面无花屏崩溃；终局画面本轮未在登录后点测（登录输入时序不稳定，见遗留） |
| **1.40** | ① 开始菜单「关机/重启/注销」三项合并为单个「关机..」入口，点击全屏压暗弹出对话框，内含 关机/重启/注销 三按钮，分别走 `kernel_shutdown`/`kernel_reboot`/`user_logoff`；登录窗口 `MSG_CLOSE` 忽略，不允许关闭绕过。② 关机/重启进入时置 `g_power_lock` 冻结 DWM 合成，避免提示文字被后续 Present 覆盖；ACPI PM1a(0x604) 写 `SLP_TYP=5 | SLP_EN(0x3400)`，保留 Bochs `0x8900` / 旧 `0xb004` 兜底。③ 启动登录前置：桌面图标/任务栏仍由 `g_logon_done` 门控，登录前不生成；实测开机即全屏登录、无后台任务栏/图标泄漏 |
| **1.41** | 核实登录键盘投递链路正常（此前"回车不到达"为 QEMU `sendkey` 键名 `Return` 误用，应为 `ret`）；电源对话框面板加高至 180px、按钮上移，三按钮完整显示不裁切；打开对话框先 `sm_close()` 关闭开始菜单。实机冒烟：登录 → 桌面 → 开始菜单 → 关机选项对话框渲染正常，注销退回登录屏正常 |
| **1.42** | 属性对话框补多标签页：常规 / 安全 / 详细信息 三标签可点击切换；常规页保留类型/位置/大小/占用/日期/属性复选框与改名编辑；安全页组或用户名 + 权限只读示例；详细信息页类型/位置/大小/版本/描述/日期。内核编译通过；`更改(C)`/`高级(D)` 按钮仍为占位，标签页待登录后实机点测（鼠标坐标偏移见卡点） |
| **1.43** | 登录与电源全屏遮罩去除窗口 chrome：新增 `SHTF_NOCHROME(0x800)`，dwm 层 `l_win=0` 不画标题栏/三按钮，`change_wtitle8`/`make_wtitle8` 对该标志不下发标题；电源片 `slide(0,0)` 全屏覆盖。实机核验：登录屏无标题栏，电源对话框全屏压暗、面板无最小化/最大化/关闭按钮，切焦点后 chrome 不复现 |
| **1.44** | 新增内置应用记事本 `note.c`：新建/打开/保存（固定 `NOTES.TXT`）、多行编辑、退格/删除/左右/Home/End/回车、字符计数；开始菜单实测开窗与键入编辑。限制：文件选择对话框与中文输入法未接入，保存重启后持久化待复测 |
| **1.45** | 新增内置应用计算器 `calc.c`：整数四则运算、等号、清空、正负号、退格、小数点占位；开始菜单实测开窗与数字键入。限制：测试鼠标坐标偏移致按钮未稳定命中，运算结果待鼠标校准后复测；键盘 `+`/`=` 测试脚本未送达；暂不支持浮点/括号/百分号 |
| **1.46** | 新增内置应用日志查看器 `logview.c`：枚举根目录 `.TXT/.LOG`，左侧文件列表 + 右侧只读正文，刷新按钮、↑/↓/Home/End 滚动，状态栏文件名+大小；开始菜单实测开窗、列表枚举、正文渲染正常。限制：文件切换选中受测试鼠标偏移（缺陷 #11）未点测；`c:\system\logs\` 分目录与 panic/boot/net 分类未做。版本水印统一刷新为 Alpha 1.46 |
| **1.47** | uilib 控件库模块化拆分规划落地（附录 H 全组件矩阵）：`uilib.c` 基础批、`uilib2.c` 表单批、`uilib3.c` 视图批、`uilib4.c` 框体/弹层批。本批实现 `uilib2.c` 三个表单控件：`UI_RADIO` 单选按钮、`UI_STATIC` 静态标签（左/中/右对齐 + 可选凹陷框）、`UI_GROUP` 分组框；头文件结构体/原型与 Makefile 链接已接入，内核编译链接通过。组合框/多行编辑/水平滚动条及视图批、弹层批留后续批次 |
| **1.48** | 继续把附录 H 矩阵中可落地的库原语补齐：`uilib2.c` 增组合框 `UI_COMBO`、多行编辑 `UI_MEDIT`、水平滚动条 `UI_HSCROLL`；新建 `uilib3.c` 落地列表视图 `UI_LISTVIEW`/`UI_LVCOL`、树 `UI_TREE`/`UI_TNODE`、标签页 `UI_TAB`、复选列表 `UI_CHECKLIST`、分隔条 `UI_SPLIT`；新建 `uilib4.c` 落地消息框 `UI_MSGBOX`、状态栏 `UI_STATUSBAR`、工具栏 `UI_TOOLBAR`、提示 `UI_TOOLTIP`、滑块 `UI_TRACKBAR`、微调 `UI_UPDOWN`、图片框 `UI_PICTURE`、属性网格 `UI_PROPGRID`、托盘 `UI_TRAY`、轮询式定时器 `UI_TIMER`。头文件与 Makefile 链接接入，内核编译链接通过，QEMU 启动登录→桌面无花屏崩溃、串口无 panic。控件暂为库原语，未挂到内置应用界面；FileDialog 仍待做 |
| **1.49** | 补齐附录 H 矩阵最后一个弹层控件：新建 `filedlg.c` 打开/保存文件对话框（目录枚举、目录进入、文件选中、确定/取消；打开走 `f32_read_at` 载入共享文档缓冲后释放读取缓冲，保存走 `f32_create_at` 写回，覆盖前先 `f32_delete_at`）。记事本 `note.c` 打开/保存按钮接入 FileDialog，不再固定读写 `NOTES.TXT`。头文件原型与 Makefile 链接接入，内核编译链接通过，QEMU 启动→桌面无花屏崩溃。对话框枚举/选中/读写闭环待鼠标校准复测；其余 uilib2/3/4 控件仍为库原语未挂实窗 |
| **1.50** | 地基第一批（先夯实底层，不堆上层功能）：① PE 加载器加固（`pe.c`）：补按序号导出/导入、资源三级目录解析（`pe_find_resource`）、导入/重定位 RVA 越界守卫；② 异常崩溃回收骨架（新增 `exc.c` + `naskfunc.nas` 9 个异常入口）：注册 #0/#3/#6/#7/#8/#9/#0A/#0B/#0E 向量到统一分发；ring3 崩溃任务移出调度队列并记录串口/LOG，复用 end_app 退出；ring0 内核态异常走 `log_dump` 后停机，不再整机死锁。内核编译链接通过，QEMU 冒烟进登录屏、串口无 panic、中文显示正常。遗留：真正独立地址空间隔离需分页（9.2）；崩溃任务映像/窗口回收沿用正常退出路径，待补；DLL DllMain 入口钩子预留未强制调用；IRP 兼容层、PAE/64 位、SMP 属后续大批次 |
| **1.51** | 收尾修补（不改变地基路线）：① 修复 `sound.c` 延时函数 `snd_wait()` 误用 `task_sleep(struct TASK*)`——把毫秒数当任务指针传，属潜在崩溃点；改为基于 100Hz 节拍 `tick10_get()` 的等待循环 + `io_sti()/io_hlt()` 让出 CPU（与关机/重启延时范式一致）；② `note.c` 补 `#include <stdio.h>`，消除 `sprintf` 隐式声明。编译链接通过，QEMU 32 位冒烟进登录屏、串口无 panic、中文正常；剩余告警均为未使用变量/静态函数，不影响运行，留待后续清理。`g_demo=0` 保持真实登录 |
| **1.52** | 64 位试验内核 SMP 卡点打通（`E:\OSDev\myos64`）：定位并修复 AP 唤醒后三重置——根因是 trampoline 把 `[bits 16]` 的串口过程被 bits32/64 跨段 call，call/ret 编码错位返回垃圾地址；改为去掉跨段串口过程、真实模式 DS/ES/SS=0、pm_entry 设 esp=0x7c00。实测 `-smp 4`：3 块 AP 全部进入 `ap_entry()`，`ap_ready=3`（3 AP online），`kernel alive`，稳定约 20s 无复位无 panic。32 位交付镜像本轮未重建，仍为 1.51；遗留每核 TSS/`%gs`、AP 中断/IPI 注册、自旋锁、分核调度与 TLB shootdown（见 9.1） |
| **1.53** | PE 闭环续作（32 位主线 `pe.c`/`naskfunc.nas`/`bootpack.h`）：① **DllMain 入口调用**——EXE 导入绑定成功后、ring3 入口前，stdcall 桩 `pe_call_dllmain` 调各 DLL 入口（`hinst=img, reason=1=DLL_PROCESS_ATTACH, reserved=0`），空入口/RVA 越界跳过；② **导入递归 + 环/深度防护**——`pe_load_module` 映射后递归绑定本 DLL 自身导入表；`PE_MOD` 加 `loading/bound`，同名正在加载判环（A→B→A 失败），深度上限 `PE_MAXDEPTH=8`，超限返回 -12。编译链接通过，QEMU 冒烟进登录屏、DWM 合成器上线、串口无 panic。遗留：Win32 API 转发子集（③）、原生 PE 真机回归（④，镜像内暂无 PE 测试二进制） |
| **1.54** | 64 位试验内核 SMP 续作（`E:\OSDev\myos64`，`smp.c`/`smp.h`/`asm64.asm`）：① 每核私有区 `struct percpu`（按初始 APIC id 索引），BSP/AP 经 MSR `IA32_GS_BASE=0xC0000101` 置 `%gs` 基址，`this_cpu()` 回读，BSP 自检 `gs_apic=0`；② 基础 irqsave 自旋锁 `smp_lock/smp_unlock`（`cli`+`xchg` 自旋，解锁 `sti`，暂不支持嵌套）；③ AP 入口补 `lapic_init()` 使能自身 LAPIC SVR/TPR。`build.ps1` 编译链接通过，QEMU `-smp 4` 实测 3 AP online、`kernel alive`、无 exception。遗留：AP 中断/IPI 向量注册、分核调度、IPI + TLB shootdown（见 9.1） |
| **1.55** | 64 位每核 TSS + IST 故障栈（`E:\OSDev\myos64`，`smp.c`/`smp.h`/`idt.c`）：C 侧重建扁平 GDT（保留原代码/数据选择子），为每核构建 16 字节 64 位 TSS 描述符（`struct tss64`：RSP0/RSP1/RSP2 + IST1–7），BSP/AP 分别 `lgdt` 后 `ltr`；BSP RSP0=0x200000，AP RSP0=各自 16KiB 堆栈顶；每核另分配 16KiB IST1 专用故障栈，`#DF`（向量 8）IDT 门切到 IST1。修复两处根因：`gdtr` 伪描述符缺 `#pragma pack` 致基址被对齐填充挤偏；TSS 访问字节误用 0x99（S=1）应为 0x89（S=0 系统段、type=0x9 可用 64 位 TSS）。编译通过，QEMU `-smp 4` 实测 3 AP online、`kernel alive`、无 exception。遗留：AP 中断/IPI 向量注册、分核调度、IPI + TLB shootdown（见 9.1） |
| **1.56** | 64 位图形栈起步：VBE 帧缓冲接通（`E:\OSDev\myos64`，`boot/head.asm`/`kernel/fb.c`/`fb.h`/`vga.c`/`build.ps1`）。① 实模式经 INT 10h 探测 VBE 控制器（0x4F00）+ 模式信息（0x4F01，模式 0x105 = 1024×768×8bit），成功后 0x4F02 切到 LFB 模式，把 w/h/pitch/bpp/lfb 写到物理 0x600 紧凑块；② 新增 `fb.c`/`fb.h` 从 0x600 读帧缓冲几何，`fb_clear` 清 LFB、`fb_draw_char` 用内嵌 8×16 ASCII 字形表（由 32 位 `hankaku.bin` 经 `build.ps1` 生成 `obj/hankaku_data.h`）逐像素写 8bpp 帧缓冲；③ `vga.c` 改双路：`fb.ok` 非零走 LFB 字符路径（8×16 字格、换行/回车/制表/折行、满屏 `fb_scroll_up` 整屏上滚一行清末行），否则保留原 0xB8000 文本路径兜底。编译链接通过，QEMU `-smp 4` 串口冒烟：3 AP online、`kernel alive`、无 exception；截图核对 LFB 上白字黑底 ASCII 正常渲染（1024×768×8，pitch=1024，lfb=0xfd000000）。**尚未到桌面**：64 位侧还缺窗口管理、任务栏/图标、dwm 合成、键鼠中断接入、进程/应用模型；按 32/64 对等基线后续逐项对齐 32 位主线。遗留：长路径末行右侧裁切、非 ASCII 字符暂映射为 `?`（中文点阵未接） |
| **1.57** | ① 32 位主线小修（`calc.c`/`note.c`/`filedlg.c`/`bootpack.h`）：修复普通窗口标题栏被自身整窗填充覆盖（缺陷 #12）——DWM chrome 与应用共享同一表面，`calc.c` 背景填充从标题条带 y=24 起、读数框下移避让；加固计算器数字解析（跳过 '.' 等非数字位）；修复记事本保存提前置“已保存”（缺陷 #14）——FileDialog 回传成功/取消/失败结果，记事本轮询写回成功后才置“已保存”。② 64 位试验内核堆分配器补隐式头空闲链表（`mm.c`）：`kmalloc` 首次适配回收块并切分，`kfree` 回收入链（暂未做相邻空闲块合并）；`build.ps1` 编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception。遗留：32 位计算器实机复算、记事本保存持久化待鼠标校准后复测；右下角拉伸卡顿（#15）、开窗任务栏闪烁等其余缺陷未动；64 位堆相邻合并、进程独立地址空间隔离、桌面/窗口/键鼠输入待做 |
| **1.58** | 64 位地基续作（`E:\OSDev\myos64`，`mm.c`/`smp.c`/`smp.h`/`idt.c`/`lapic.h`）：① 堆空闲块前向合并——`kfree` 回收入链时与物理相邻后续空闲块合并，消除相邻碎片（无 footer/后向指针，前一邻居暂不反向合并）；② IPI 骨架——固定向量 `0x80` 重调度 / `0x81` TLB shootdown，IDT 分发改为向量 `≥0x80` 走 `apic_irq_handler()`（记账 `percpu.ipi_count` 后 EOI），不再误入异常停机路径；`smp_broadcast_resched()` 向在线 AP 发重调度 IPI。**活探测未开**：AP 切开中断并由 BSP 主动 ping 时早期中断上下文不稳、QEMU 二次复位，活动回环探测已禁用，AP 仍 `cli/hlt` 空转；待硬化每核栈/共享 IDT-GDT/TSS-IST/EOI 后再启用回环验证（台账 #10）。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception。32 位主线本轮未重建，仍为 1.57 |
| **1.59** | 64 位地基加固（`E:\OSDev\myos64`，`mm.c`/`mm.h`/`asm64.asm`/`acpi.c`/`acpi.h`/`kmain.c`）：① **堆双向相邻合并 + 碎片统计**——块头记录 `prev_size` 支持前驱反向合并，后继/前驱空闲块均并入；新增 `mm_heap_stats()` 输出已分配字节/已用块/空闲块；② **ISR 桩硬化**——`isr_common` 完整保存/恢复易失 + 非易失寄存器，修正 16 字节栈对齐，为 AP 开中断铺路（未改当前 `cli/hlt` 行为）；③ **ACPI 拓扑枚举补强**——每 CPU 记录 ACPI processor id / flags，预留 `package/core/smt` 层级与兄弟关系槽位。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception；post-SMP 堆统计 7 块 / 114,688 字节（3 AP 栈 + 3 IST 故障栈 + BSP 故障栈）与占用吻合。32 位主线本轮未改源码，保持 1.57 基线 |
| **1.60** | 64 位 SMP 活闭环打通（`E:\OSDev\myos64`，`smp.c`/`idt.c`/`idt.h`/`lapic.c`）：① **AP 侧重载共享 IDT**——AP 复位 IDTR base=0、不继承 BSP IDTR，新增 `idt_reload()` 在 AP 入口显式 `lidt` 共享 IDT 后再开中断；② **AP sti/hlt 空闲**——修正 `cpu_halt()` 在 AP 空闲循环里 `cli` 关中断导致 IPI 被屏蔽的根因，改 `cpu_idle()`（sti/hlt）空闲，中断可唤醒；③ **IPI 投递改 edge trigger**——`lapic_send_ipi` 去掉 level/trigger 位，物理固定向量边沿投递；④ **BSP ping 回环验证**——在线后向各 AP 发 `LAPIC_VEC_RESCHED` IPI，读回 `percpu.ipi_count`，实测 apic=1/2/3 各 **=1**，全路径 ICR→LAPIC→IDT→handler→EOI 打通。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。遗留：分核调度、0x81 TLB shootdown 远端 invalidate 原语、拓扑层级映射；32 位主线未改，保持 1.57 |
| **1.61** | 64 位 TLB shootdown 远端 invalidate 原语骨架（`E:\OSDev\myos64`，`smp.c`/`smp.h`/`asm64.asm`/`asm64.h`）：① percpu 加 `shootdown_vaddr` 待处理槽 + `tlb_shootdowns` 计数；② 0x81 handler 读本核槽位 `invlpg_page(vaddr)` 远端 invalidate 并记账（新增 `invlpg_page` 汇编桩）；③ 新增 `smp_shootdown_ipi(apic_id, vaddr)`：先写目标 percpu 槽再发 0x81 IPI；④ 回环验证：BSP 给各 AP 发带探针 vaddr `0xdead0000` 的 0x81，读回 `tlb_shootdowns=1`、vaddr 一致。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。此为进程独立地址空间隔离的前置原语；遗留：分核调度、批量页表项 shootdown 列表、拓扑层级映射；32 位主线未改，保持 1.57 |
| **1.62** | 64 位分核调度骨架（`E:\OSDev\myos64`，新增 `sched.c`/`sched.h`，改 `kmain.c`）：① 任务描述符 `struct task`（tid/state/cpu/priority/stack_top/entry/链表），状态 `TASK_RUNNABLE/RUNNING/IDLE`；② per-CPU 运行队列（按 APIC id 索引）+ 每核 idle 任务兜底；③ 队列 API：`sched_enqueue/dequeue/pick_next/idle_task/runnable_count`，pick-next 取就绪队首、空则回落 idle；④ 启动注册 4 核运行队列与 idle 任务，串口打印各核 runnable 计数。**尚未接上下文切换**：栈/寄存器保存恢复桩、真正可调度任务、跨核迁移下一层接入。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。32 位主线未改，保持 1.57 |
| **1.63** | 64 位调度上下文切换桩 + 内核线程切换跑通（`E:\OSDev\myos64`，改 `asm64.asm`/`asm64.h`/`sched.c`/`sched.h`/`kmain.c`）：① 汇编桩 `task_switch(prev,next)`——依次保存 `rbx/rbp/rsi/rdi/r12~r15`，把 prev 当前 `rsp` 写回 `[prev+16]`，加载 next `stack_top` 为新栈顶，再恢复八个被保存寄存器后 `ret`；② `sched.c` 补 `current[MAXCPU]` 当前任务指针、`sched_bind_current`、`sched_switch_to`（prev=0 防空写）、`sched_yield`（当前任务重新入队）；③ `sched_create_task` 分配 16KiB 私有栈并构造初始帧：栈顶依次压入 `entry`（ret 目标）与 `r15/r14/r13/r12/rdi/rsi/rbp/rbx` 全零槽，`stack_top` 指向 rbx 槽；④ `kmain.c` 绑定 BSP main task、创建 worker 内核线程，主循环 `pick_next` 取就绪任务、非当前则 `sched_switch_to`。实测 worker 入口被进入，`worker tick 1~5` 多轮往返切换保存/恢复正确，无 EXCEPTION/FAULT/TRIPLE，20s 长稳无二次复位。遗留：跨核迁移、0x80 重调度 IPI 与调度联动、批量页表项 shootdown 列表、APIC ID→包/核/SMT 拓扑映射；32 位主线未改，保持 1.57 |
| **1.65** | **32 位 SMP 地基打通 + 内核加载截断修复**（`E:\OSDev\myos\haribote`，新增 `smp.c`/`smp_tramp.nas`，改 `naskfunc.nas`/`dsctbl.c`/`bootpack.c`/`bootpack.h`/`Makefile`/`asmhead.nas`/`ipl32.nas`）：① ACPI RSDP/RSDT/MADT 解析（memtest 之前，取 LAPIC 基址与处理器表）；② 4096B 实模式→保护模式 trampoline 钉在 0x7000，INIT（0x6500/0x4500）+ SIPI×2 唤醒 AP，AP 经临时 GDT 0x7E00 进保护模式、`RETF` 进内核 C 入口，再用真 GDT(0x270000)+共享 IDT；③ per-CPU 表（apic id/online/私有 16KB 栈/IPI 与 TLB 计数）、IPI 0x80/0x81/0xFF、`smp_lock/unlock`（cli+xchg）；④ **修 `asmhead.nas` 硬编码 512KB 内核拷贝长度**——内核涨到 530KB 后尾部 4KB blob 不被搬入，AP 实际执行的是零字节；改为按 ipl32 实读扇区数计算（1MB 上限守卫）；⑤ `smp_init` 前移到 `task_run` 之前，避免任务上下文长轮询；⑥ 诊断槽 0x8000 段（QEMU `xp` 读取）替代不可靠的串口日志。实测 `-smp 4`：M_REAL/PM/C=0xA1/0xA2/0xA3、AP_ON=4、ONLINE=4、IPI_OK=3、TLB_OK=3，登录屏/桌面正常；`-smp 2`=2 核、`-smp 1`=单核优雅退化。遗留：每核 TSS/`ltr`、分核调度、PAE 分页后的 TLB shootdown、MADT 拓扑层级 |
| **1.66** | **32 位 SMP 续作：每核 TSS / 跨核调用 / 并行归约 / AP 内核线程**（`E:\OSDev\myos\haribote`，`smp.c` 涨到 1,147 行，改 `naskfunc.nas`/`dsctbl.c`/`bootpack.h`）：① 每核 TSS（GDT 700+，`esp0`=该核私有栈）+ AP `ltr`，四核 TR = 0x0018/0x15E8/0x15F0/0x15F8；② IPI 0x82 跨核函数调用 `smp_call()`（两参数 + 返回值 + 该核 RDTSC 拍数），自测 CALL_OK=3、SUM=EXP=939；③ `smp_parallel()` 切片并行归约，1MB 块四核 SEQ_SUM=PAR_SUM 且最慢片 33.4M 拍 vs 单核 126.4M 拍 ≈3.8x；④ AP 内核线程调度骨架：32KB 线程栈、per-CPU SPSC 就绪队列、`smp_ctx_switch` 上下文切换、`smp_thread_boot/exit`、`smp_ap_idle` 主循环，3 线程自测 THR_OK=3、SUM=EXP=0x07F80000；⑤ 诊断槽 21~31 扩展 + 0~3 回写；⑥ 版本 1.66，单/双/四核回归通过。 |
| **1.67** | **32 位 SMP 续作：CPUID 拓扑枚举 + 全局工作队列**（`E:\OSDev\myos\haribote`，`smp.c` 涨到 1,494 行，改 `naskfunc.nas`/`about.c`/`bootpack.c`/`ui2.c`）：① `smp_cpu_info()` 每核经 CPUID 取最大基本 leaf、leaf1 逻辑核数/HTT、leaf 0xB 层级（SMT/核/包/包 id），无 0xB 时回退 leaf 4 + `0x80000008`；② 实测默认 qemu32 回退路径 `SMT=1/CORE=4/PKG=1/LOGICAL=4`，`qemu-system-x86_64 -cpu max -smp 4,cores=2,threads=2` 的 0xB 路径 `SMT=2/CORE=2/PKG=1/LOGICAL=4`；③ 全局工作队列（32 槽 + CAS 领取 + 广播唤醒），8 个 64KB 任务无指定核投递，JOB_OK=8、SUM=EXP=0x03FC0000、JOB_MASK=0xE（3 AP 各自领到）；④ 诊断槽迁到 64~72 并加 BSP CPU 签名 73~76，避开 bootpack.c 占用的 0x8090~0x80A4；⑤ 版本 1.67，四核回归、桌面与水印正常。 |
| **1.68** | **32 位 SMP 续作：全局内核锁 + per-CPU 运行队列/工作窃取 + 大小核识别**（`E:\OSDev\myos\haribote`，`smp.c` 1,835 行）：① `smp_bkl_enter/leave` 大内核锁（cli+xchg、保存恢复 IF、层级 CORE→GUI→FS→NET 逆序计数），4 核各 2 万次自增总计 80,000 精确、争用 7.3 万次、逆序 0；② per-CPU 运行队列改带锁环，任意核可投递并广播 0x80 唤醒所有 AP；新增 `smp_thread_steal()` 摘最忙队列队尾，线程加 `affinity`/`run_cpu`；③ 4 个线程全投一个 AP，实测 STEAL=2~4、ANY_MASK=0xE、SUM=EXP=0x07F80000（修前 STEAL=0、全串行）；④ 大小核识别 `CPUID.7.0:EDX[15]` + `CPUID.1A`，槽 106~108；⑤ 诊断槽扩到 96~108、清零/读取 128 槽；⑥ 版本 1.68，四核回归与桌面正常。 |
| **1.69** | **32 位 SMP 续作：每核 LAPIC timer + 抢占式时间片**（`E:\OSDev\myos\haribote`，`smp.c` 2,010 行，另改 `naskfunc.nas`/`dsctbl.c`/`bootpack.h`）：① `smp_lapic_timer_start()` 每核周期定时器（TDCR=0x0B、LVT_TIMER=0x83|periodic、TICR=0x00100000），AP 在 `lapic_enable()` 后自启，空闲核有了周期唤醒源；② IDT 0x83 门 + `_asm_inthandler83` 桩，`smp_ipi_handler` timer 分支先 EOI 再调度；③ `smp_timer_tick()` 时间片耗尽即 `state=4` + 本地入队 + `smp_ctx_switch` 到 idle（中断里换栈，剩余 handler 悬在线程栈上，恢复后 unwind 到 iret）；④ `smp_ap_idle` 三态收尾区分退出/让出/被抢占，杜绝重复入队；⑤ 自测两个死循环线程同核交替：PR_OK=1、PR_C0=36,192、PR_C1=68,782、PR_SLICES=4、PR_TICKS=79，同时 LOCK/ANY/STEAL/THR 全绿；⑥ 诊断槽 109~113、读取 128 槽；⑦ 版本 1.69，桌面与水印正常。 |
| **1.70** | **32 位 SMP 稳定性**：① QEMU TCG `record_save` 断言根治——跳板参数块/GDT/实模栈全在 `0x7000` 代码页内，逐次唤醒都往“已翻译代码页”写数据；参数块移 `0x6EF0`、临时 GDT `0x6E00`、GDTR `0x6F30`、实模栈 `0x6C00`，诊断槽 `0x7100 → 0xA000`（独立固定页），`smp_trampoline_reserve()` 钉 `0x1000~0xAFFF`。② **4 核只上线 2 核的根因**：`smp_udelay()` 用 `RDTSC`，而 QEMU qemu32 模型 RDTSC 冻结（槽 32/33 恒 127），BSP 卡在首个 uid 永不返回；改为 **PIT ch2 mode2 自由运行（divisor 65536）+ latch 读 + 回绕累加 + 硬上限**，`smp_wake_ap` 补 INIT deassert。③ **抢占后线程永远关中断跑**：切换发生在 timer 门内 IF=0，切回 idle 后未 `sti`；`smp_ap_idle` 补 `io_sti()`。④ 自测项解耦：CALL_SUM 独立槽、迁移测试期 `smp_steal_off`、单 AP 时 MIG/BAL 写 `0xFFFFFFFF` 表示 N/A。 |
| **1.71** | **CPU 使用率统计**：新增 `cpustat.c`（BSP 走 PIT tick、AP 走 LAPIC timer tick，100 tick≈1s 窗口，统计块必须落固定页 `0xB000`，否则 tick 写代码页再触发 `record_save`）；`tm2.c` 进程页加 `CPU%` 列、性能页加 `CPU CORES` 每核面板；当时 4 核 AP 唤醒仍卡，`run.bat` 暂改 `-smp 1`。 |
| **1.72** | **4 核 SMP 复活 + LAPIC 标定 + 每核面板修复**：① `smp_timer_calibrate()` 三次采样取最小，实测 **LAPIC 输入时钟 1GHz ±0.01%**（`CAL_HZ_M=1000`），10ms 节拍 `TICR=10,000,250`；② 每核面板三重修复——`boxfill8` 是 8bpp 索引而 sheet 已 32bpp（旧代码整格涂成垃圾色）→ 全改 GDI；格子 36→44px 防标签/百分比压字；`uhnum` 不终止不清零导致 `0%U1` → 独立缓冲 + 清零；③ 进程页同批修复：5 处 `boxfill8` 8bpp 索引（表头带/选中行）改 GDI，`CPU%` 列改 `unum_s()` 清缓冲（原来显示 `0%0%`）；④ `run.bat` 恢复 `-smp 4`，版本串 `1.70→1.72`；⑤ 实测 `-smp 4` 全绿（ONLINE=4、IPI/TLB/CALL/THR/JOB/LOCK/ANY/PR/PRIO/MIG/BAL 全过），任务管理器进程页+性能页常开 60 秒 QEMU 存活。 |
| **1.73** | **FPU/SSE 现场保存（ring3 任务调度前置）**：`struct SMPTHREAD` 加 `fpu` 指针 + 静态池 `smp_fpu_pool[MAX][528]`（16 字节对齐，FXSAVE 要求）；新线程镜像初始化成 `FCW=0x037F`/`MXCSR=0x1F80`（全零会把 SSE 异常全开）；idle 派发前 `fxrstor`、timer 抢占前 `fxsave`、新增 `smp_thread_yield()`（fxsave→state=1→切 idle）；`asm_fpu_enable()` 清 `CR0.EM/TS`、置 `MP/NE` + `CR4.OSFXSR/OSXMMEXCPT`，BSP 与 AP 各调一次；老 nask 用 DB 字节发 FXSAVE/FXRSTOR/FNSTCW/FLDCW/CR 访问。自测两线程各持不同 x87 控制字交替让出 1200 次：`FPU_OK=2`、A=`0x033F`、B=`0x073F`；**负对照（去掉 fxrstor）A 失配 336 / B 失配 742**，证明自测有效。1.72 全部 SMP 数据复现，`-smp 4`/`-smp 1` 桌面正常，版本串 1.73，`SystemKernel.exe` 557,556B。 |
| **1.78** | **32 位多核任意核数 + 光驱（ATAPI / ISO9660）**：① 每核表（`smp_cpu/tss/runq` 及 runq 头尾锁、BKL 现场）全部改指针 + `smp_cap`，`smp_zalloc()`/`smp_alloc_cpu()` 从内核高端堆按 4KB 分配，`SMP_MAX_CPU=256` 只作防越界上限；MADT 早期扫描用静态临时表 `smp_apid/apfl[256]`；`task_max_cpu` 变运行时量（`taskctl->cpu` 按此分配）、`CS_NCPU` 32→256（诊断块仍收在 `0xB000`~`0xEEDC`）。实测 `-smp 4/8/16/32/48/64` 全 `LOGON OK`（`per-cpu tables=0x40` @64 核）。② 新增 `atapi.c`（双通道双盘、`0xA1` 判 ATAPI、PACKET/READ(10)/READ CAPACITY/SENSE）与 `iso.c`（PVD 挂载、逐段解析、列目录、顺序读），启动日志 `CD: atapi ch=1 drv=0 blocks=98344`、`ISO: mounted vol=MYOS_2026`；新增 `cdrom.c` 光盘浏览窗口（开始菜单「光盘」，左列目录右列正文预览）+ 控制台 `cdrom`/`isols`/`isocat`。③ 两个真 bug：`mkiso.py` 目录记录总长/名字长度字段写偏 → 根目录只能列出 1 条；`iso_read` 直读调用方缓冲 → 短缓冲越界打烂栈（`EXC #14 eip=0x5c`）。④ 镜像上限 1140→1148 扇区（终点 `0x9F800` < EBDA `0x9FC00`），`SystemKernel.exe` 583,944B / 1141 sectors。遗留：Joliet/Rock Ridge、光驱进「我的电脑」盘符、弹盘/换盘、exe 双击运行、AHCI 光驱、48 核偶发 DWM GPF。 |
| **1.77** | **32 位每任务地址空间内核设施**：`pg.c` 加 `pg_as_new`（复制内核 PD 得私有目录）/`pg_as_map4k`/`pg_as_unmap4k`/`pg_as_probe`/`pg_as_free`/`pg_as_use`，用户窗口固定 `0x20000000`–`0x203FFFFF`（RAM 之上、PCI hole 之下的空白段，内核映射里 not-present，故私有映射零冲突）；`task_set_pd()` 只写 `tss.cr3`，换地址空间靠硬件任务切换自动装载 CR3，切换路径零改动。隔离自测：同一 VA 在 A/B 两个目录映射两块不同物理页，写读互不可见、内核目录仍为 0，**`iso=1`**（槽 88~95）。回归：4 核/单核带网卡均 `LOGON OK` + 桌面水印 `Alpha 1.77`，`#PF` 0、无 `EXC`；`SystemKernel.exe` 566,708B / 1,107 sectors。 |
| **1.76** | **32 位分页底座（identity map）**：新增 `pg.c`——64MB 以下 4KB 页（PTE 带 user 位，页 0 必须映射），64MB~`memtotal` 与 3G~4G 走 4MB PSE（3G~4G `PWT|PCD` uncached 覆盖 LFB/LAPIC/IOAPIC），`memtotal`~3G 故意不映射；`memman_alloc_high_4k` 从最高块切页表，`asm_paging_on` 置 PG|WP+PSE，AP 经 `pg_on` 晚加入；`#PF` 打印 CR2/errc 并记槽 80~87。两个真 bug：① 硬件任务切换从 TSS `0x1C` 装载未初始化的 `cr3` → `#PF`/`#DF` 三重故障无限重启（`task_set_cr3_all`/`smp_tss_set_cr3_all` 补真值）；② 网卡守护任务 level 2 常驻饿死 level 9 内核任务 → 挂 rtl8139 就登录不了（改到 `MAX_TASKLEVELS-1`）。实测 4 核/单核 × 有/无网卡四组合全 `LOGON OK`，全核 `CR0=80010033 CR3=0ffff000 CR4=610`。 |
| **1.75** | **TASK 级 per-CPU 运行队列 + 跨核迁移**：`struct TASKCPU`（`tid`/`now_lv`/`lv_change`/`switches`/`steals`/`level[10]`）每 CPU 一张 10 级队列，`TASKCTL` 只留 `cpu` 指针 + `tasks0[1000]`；`task_now()` 改返回本核任务，`task_run_cpu`/`task_cpu_take`/`task_switch_cpu`/`task_steal_l`/`task_take_l`/`task_to_idle` 负责跨核派发、偷取、回 idle（AP 的 TR 本就是 per-CPU TSS，`farjmp(0, smp_cpu_tss_sel(cpu))` 精确回到 `smp_ap_idle()` 之后）；FPU 现场随任务跨核（换出 `fxsave`、换入 `task_fpu_restore_now`）。两个真 bug：① 队列块 300KB 走低端堆会压掉 `0xA000` 诊断页/`0x8000` 标记（登录窗变空框、DWM 掉 legacy），改 `task_alloc_high()` 从最高空闲块取（`TCTL=0x4C0000`、`TCPU=0x50B000`）；② `timer_settime(task_timer, …)` 原先只在真正 farjmp 时执行，"下一个还是自己"时定时器不再装填 → 首次轮转后永久无切换（表现：卡在 `DWM: wait t0` 整 6 秒、`attach timeout`、`BOXFILL bad`），改为无条件重装填。4 核/单核均进桌面，水印 `Alpha 1.75`，1.74 基线槽位全复现 |
| **1.74** | **任务级 FPU/SSE 现场 + TS/#NM**：`struct TASK` 加 `fpu`/`fpu_raw`（528B 镜像、16B 对齐，`memman_alloc` 分配、退役 `task_fpu_release` 归还、复用槽重写默认态）；`task_switch`/`task_sleep` 在 `farjmp(0,sel)` 前 `fxsave`、返回后 `task_fpu_restore_now()`（清 TS/EM + `fxrstor`）；**硬件任务切换会把 CR0.TS 置 1**，新任务首条浮点指令即 `#NM`（表现为 `EXC #7 eip=0x10` 乱帧 + 连锁 `#0/#6` 停摆），所有新任务入口（idle/console/dwm/net/netcheck/自测）统一先清 TS；`exc_dispatch` 对 vector 7 加惰性兜底（清 TS + 恢复镜像 + `IRETD` 重执行），不再杀任务。启动自测两任务各持不同 x87 控制字交替 40 次抢占：`TASK_OK=2`、失配 0、A=0x033F、B=0x073F，`-smp 4`/`-smp 1` 均通过且串口无 `EXC`；版本串 1.74，`SystemKernel.exe` 558,628B。 |

---

## 十一、下一步（建议顺序）

> 已完成：8.5 控制台回归、8.6.3 滚动条、8.2 右键中文、D1/D2/D3 任务管理器、核心进程保护、设备管理器五项、进程树父 PID/命令行、SPD 内存通道（QEMU 兜底）、#71 GB18030 全量点阵字库接线。

0. **先校准测试鼠标坐标**：`E:\OSDev\test` 脚本相对移动有纵向偏移，点测菜单/对话框易错位；改绝对鼠标协议或校准后，再把属性标签页、电源对话框及既有内置应用逐一实机点测。
1. **字库续作（附录 F 剩余）**：#72 字库移出内核 + `fonts.ini` + 补 dwm 文件读通道 → #73 多字号（扩 `DWMCMD`）→ #74 TTF 抗锯齿随 Aero
2. **扫描新增硬件 + 驱动安装向导**（依赖附录 B #52 的 IRP 兼容层，最后一批 UI）
3. ~~8.3 / 8.4 右键菜单乱码与属性对话框中文版式~~ ✅ 8.3 完成；8.4 🟡 常规/安全/详细信息标签页已上（1.42），剩 `更改(C)`/`高级(D)` 按钮实际动作。
4. ~~8.6.1 控制台改名命令提示符~~ ✅；8.6.2 🟡 8 方向边缘缩放已通，待补按窗口类型区分最小尺寸
5. **ACPI FADT 解析**：取 PM1a_CNT_BLK 地址与 SLP_TYP 取值，打通真机/不同机型真正掉电与休眠；再推进 **60 帧**（批次外让出，见「五」）→ **9.2 PAE 大内存** → **9.1 SMP**
6. **9.2 64 位迁移 C1~C4**；**8.1 mstsc**（可独立并行）
7. **磁盘工具（上层，依赖存储通路）**：#78 磁盘垃圾清理（临时/回收站/缓存/日志/残留包，预览勾选后清理）→ #77 碎片整理（仅 HDD，SSD 自动跳过）；均在 #52 驱动 IRP、回收站 #19、空间显示 #20 之后落地，SSD 侧衔接 #76 TRIM。
8. **系统工具（上层）**：#79 系统防火墙（入站/出站规则，挂网络栈通路，规则持久化 + 图形管理）；#80 msconfig 系统配置（启动选择/启动项/服务/引导/工具入口，复用 D3 与注册表数据）。


## 附录 D：任务管理器与设备管理器（2026-12-20 用户新增）

**用户要求**：①任务管理器功能与 Windows 对齐，**标出核心进程并从系统层面保护、无法结束**；②设备管理器要显示 **CPU 型号 / 缓存 / 内存型号 / 显卡型号 / CPU 频率 / 硬盘型号**，要有**扫描新增硬件**按钮，要能**给硬件安装驱动**。分档与顺序由我定。

登记为台账 **#59~#62**：

| # | 需求 | 状态 | 归属程序 |
|---|---|---|---|
| 59 | 任务管理器达到 Windows 同级功能 | 🟡 | `taskmgr.exe`（用户态，从内核拆出）；D1 进程页、D2 性能页、D3 启动/服务/会话已落地；缺 CPU%/工作集峰值/线程数/句柄数内核记账与表头排序；进程树平铺，树形缩进未做 |
| 60 | 核心进程标记 + 系统级保护（不可结束） | ✅ | 内核 `PROTECTED` 位 + `task_is_protected()` 名字兜底；进程页 `◆` 标记，选中核心时结束按钮置灰 |
| 61 | 设备管理器显示硬件详情（CPU/缓存/内存/显卡/频率/硬盘） | 🟡 | `devmgmt.exe`（用户态）；CPU 型号/频率/缓存/显卡/硬盘五项已上；**SPD 通道已落地**（`spd.c`：枚举 PCI class `0x0C05` SMBus，读 EE1004 部件号 20~33、厂商 JEDEC ID 108~109；QEMU 无 EEPROM 时兜底 `virtual memory (QEMU)`，实机 DIMM 可解析 PN/Vendor）；容量/标称频率未按代数细分硬解 |
| 62 | 扫描新增硬件 + 为硬件安装驱动 | ⬜ | 内核 PnP 最小实现 + 用户态向导；依赖附录 B #52 的 IRP 兼容层 |

### D.1 任务管理器：分三档做，先保证能用

| 档 | 页面 | 内容 | 优先级 |
|---|---|---|---|
| **D1 基础** | 进程 | 进程名、PID、CPU%、内存（工作集/峰值）、状态、线程数、句柄数；表头点击排序；**核心进程前缀标记 `◆`** 且"结束进程"按钮置灰 | P0 |
| **D2 常用** | 性能 | CPU 总占用曲线 + 每核一条（SMP 后）、内存条（已用/可用/提交）、磁盘读写速率、网络吞吐 | P1 |
| **D3 高级** | 启动/用户/服务/详细信息 | 启动项、当前用户会话、服务列表（可启停）、完整进程树与命令行 | P2 |

**落地状态（1.37）**：D1 进程页已落地七列（PID/PPID/名称/优先级/状态/类型/Command），◆ 核心标记 + 结束按钮置灰；D2 性能页已落地 CPU 曲线、物理内存、磁盘占用/读写速率、网络收发；D3 启动项/服务启停/用户会话已落地，进程树为平铺 + PPID/命令行，**递归缩进树形层级未做**。D1 缺 CPU%、工作集/峰值、线程数、句柄数的内核记账，当前未硬造数字。

**核心进程清单（初版）**：`SystemKernel`（内核自身）、`dwm.exe`、`cmd.exe`（若作为外壳）、`regsvc.exe`、`fsvc.exe`（文件服务）。保护方式：

- 内核侧：进程控制块加 `PROTECTED` 标志位；`api_kill` 遇到该位直接返回"拒绝访问"，且不提供绕过接口（连管理员也无权，只有内核看门狗能重启它）。
- 用户态侧：`taskmgr` 读取该位显示 `◆ 系统核心`，结束按钮禁用并给出提示语。
- 防止误伤自己：`taskmgr.exe` 本身不算核心，但结束它不影响系统（正好作为隔离性的自证）。

### D.2 设备管理器：信息从哪来（不猜，全靠实采）

| 字段 | 数据来源 | 备注 |
|---|---|---|
| CPU 型号 | CPUID `0x80000002~4` 品牌串，`0x1` 取家族/型号/步进 | 已可用（现有 CPUID 探测基础上补品牌串） |
| CPU 频率 | CPUID `0x16`（基频/最大频）+ TSC 标定（用 PIT/HPET 计时算实际 MHz） | 两路对比，显示"标称/实测" |
| 缓存 | CPUID `0x4`（确定性缓存参数）逐级枚举 L1D/L1I/L2/L3 容量与关联度 | 虚拟机可能返回 0，需兜底显示"未知" |
| 内存型号 | **SPD over SMBus**：读 DIMM 的 EE1004（`0x50~0x57`），解析 `0x11/0x0C` 页拿厂商 JEDEC ID、part number、频率、容量 | 需先有 SMBus/I2C 主机驱动；QEMU 下读不到则显示"虚拟内存（QEMU）" |
| 显卡型号 | PCI 枚举 class `0x03` 的 vendor/device ID 查内置 ID 表，或读 VBE/VESA 的 OEM 串 | 现有 PCI 表可扩展 |
| 硬盘型号 | ATA `IDENTIFY DEVICE`（`0xEC`）的 word 27~46 取型号/序列号/固件版本、word 60~61 取 LBA 容量；NVMe 走 `Identify Controller` | 现有 ATA 驱动补 IDENTIFY 即可 |

**扫描新增硬件**：按钮 → 重跑 PCI 枚举 + ATA/SATA 探测 + USB 总线扫描（有 UHCI 时）→ 与已登记设备表比对 → 新增项以"未知设备 ?"列出并触发驱动匹配。

**安装驱动**：三项来源——① 内置 ID 表命中（自动装）；② 指定路径的 `.sys`（走 PE 驱动加载器 + IRP 兼容层，见附录 B #52）；③ 从 U 盘/光盘选 `.inf`+`.sys` 组合（`inf` 只解析 `HardwareID`/`ServiceBinary` 两个字段，不做完整 INF 语义）。装完提示"需要重启"或直接热启动设备。

### D.3 我的排期决定（用户已授权我定顺序）

1. ✅ **先修 8.5 控制台回归**（已修，1.37 实机回归通过）
2. ✅ **`taskmgr.exe` D1 档 + 核心进程保护位**（D1/D2/D3 主体落地，核心进程 ◆ + PROTECTED 位 + 结束按钮置灰）
3. ✅ **`devmgmt.exe` 信息页**（CPU/频率/缓存/显卡/硬盘五项已上；SPD 内存型号放最后）
4. ⬜ **扫描新增硬件 + 驱动安装向导**（依赖附录 B #52 的 IRP 兼容层，放最后）
5. ⬜ 再回到 60 帧与 SMP、64 位（架构级，单独排）

---

## 附录 E：常规应用（2026-12-20 用户新增）

**用户要求**：清单里加入**纸牌、记事本、录音机、扫雷**这类常规应用。

登记为台账 **#63~#66**，并新增前置项 **#67 应用框架**：

| # | 应用 | 程序名 | 状态 | 依赖 |
|---|---|---|---|---|
| 63 | 纸牌（接龙） | `sol.exe` | ⬜ | 图形绘制 + 鼠标拖动 + 牌面资源 |
| 64 | 记事本 | `notepad.exe` | 🟡 | 已落地 `note.c`：文本编辑 + 固定 `NOTES.TXT` 读写；待补文件对话框、中文输入、选区/滚动 |
| 65 | 录音机 | `sndrec.exe` | ⬜ | 声卡采集（ADC）+ WAV 封装 |
| 66 | 扫雷 | `winmine.exe` | 🟡 | 已落地：三档难度、左键挖开、右键插旗、chord、首击安全、笑脸重开；终局踩雷铺开全部地雷 + 错误旗标划叉 + 爆炸红底、胜利墨镜脸（1.39）；**仍为内核内联任务（非独立 PE 进程）**，计时器仅在消息到达时刷新；翻格动画、音效未做 |
| 67 | **通用应用框架（前置）** | `uilib` | 🟡 | 第一批：按钮 `UI_BUTTON`、单行编辑 `UI_EDIT`、滚动条交互（`uiscroll.c`）；第二批：复选框 `UI_CHECK`、进度条 `UI_PROG`、单选列表 `UI_LIST`、文本剪贴板；第三批（`uilib2.c`）：单选按钮 `UI_RADIO`、静态标签 `UI_STATIC`、分组框 `UI_GROUP`。库拆为 `uilib.c`/`uilib2.c`/`uilib3.c`/`uilib4.c` 分模块（矩阵见附录 H）。已落地（1.48）：组合框 `UI_COMBO`、多行编辑 `UI_MEDIT`、水平滚动条 `UI_HSCROLL`、列表视图 `UI_LISTVIEW`、树 `UI_TREE`、标签页 `UI_TAB`、复选列表 `UI_CHECKLIST`、分隔条 `UI_SPLIT`、消息框 `UI_MSGBOX`、状态栏 `UI_STATUSBAR`、工具栏 `UI_TOOLBAR`、提示 `UI_TOOLTIP`、滑块 `UI_TRACKBAR`、微调 `UI_UPDOWN`、图片框 `UI_PICTURE`、属性网格 `UI_PROPGRID`、托盘 `UI_TRAY`、定时器 `UI_TIMER`；1.49 落地文件打开/保存对话框 `filedlg.c`（`ui_open_filedlg`），已接入记事本打开/保存。待补：其余控件接入真实内置应用界面做交互验证；FileDialog 枚举/选中/读写闭环待鼠标校准复测 |

### E.0 先做 #67，否则四个应用要各写一遍

抽一层轻量应用库（静态库 `.dll`/`.lib` 形态，用户态链接），提供：

- 窗口生命周期：创建/关闭/最小化/缩放回调
- 通用控件：按钮、输入框、列表、复选框、进度条、滚动条
- 文件对话框：打开/保存（复用资源管理器 `ui.c` 的目录浏览逻辑，搬到用户态 `explorer.exe` 后共享）
- 消息框：`MessageBox` 等价物（确定/取消/是/否）
- 定时器：`SetTimer` 等价物（基于内核 tick，避免每个应用自己算）
- 剪贴板：文本复制粘贴（记事本与纸牌都需要）

**没有这层，#63~#66 每个都要重复实现窗口管理**，四个应用的工作量会比框架本身大三倍。

### E.1 各应用的范围

**#63 纸牌 `sol.exe`**

- 玩法：Windows 经典 Klondike（7 列牌堆 + 4 个花色堆 + 抽牌堆，翻 1 张或 3 张）
- 视觉：52 张牌面用位图资源（`c:\system\res\cards\` 下 52 个 BMP + 1 个牌背），支持 800x600 以上任意分辨率自适应缩放
- 交互：拖拽移牌（跟随鼠标半透明虚影）、双击自动归位、右键翻牌、撤销一步、计分与计时
- 验收：能完整发牌、移牌判合法、四色各 13 张全部归位后弹出"你赢了"

**#64 记事本 `notepad.exe`**

- 功能：新建/打开/保存/另存为、编辑（撤销/剪切/复制/粘贴/全选/查找替换）、自动换行开关、字体大小
- 编码：ANSI（GBK）与 UTF-8 双语，打开时自动判别 BOM
- 中文：必须支持系统输入法（拼音）；光标随输入前进，支持方向键、Home/End、PageUp/PageDown、Shift 选区
- 大文件：1MB 以上文本按行索引增量渲染，不做全量重绘
- 验收：输入 500 行中文不卡顿、保存后重启能原样打开

**#65 录音机 `sndrec.exe`**

- 功能：录音/停止/播放/保存为 WAV（16bit PCM，44.1kHz 或 22.05kHz 可选）、显示时长与音量电平
- 前置依赖：**声卡采集通路**（AC'97 或 HDA 的 ADC + DMA 环形缓冲），当前声卡仅做到播放探测，采集需补
- 保存位置：`c:\userfolder\[用户名]\music\rec_YYYYMMDD_HHMMSS.wav`
- 验收：录 10 秒人声，存盘后在 MyOS 内能播放，导到 Windows 也能播

**#66 扫雷 `winmine.exe`**

- 功能：初级 9x9/10 雷、中级 16x16/40 雷、高级 30x16/99 雷；左键挖开、右键插旗、双击快速展开（chord）、首次点击必不为雷、计时器、剩余雷数、笑脸重开
- 视觉：数字用 7 段风格位图或系统字体，格子 16x16
- 验收：三档难度都能玩通，踩雷弹出失败提示

### E.2 排期（接在附录 D 之后）

| 顺序 | 内容 | 理由 |
|---|---|---|
| 1 | #67 应用框架（窗口 + 按钮 + 消息框 + 文件对话框 + 定时器） | 四个应用的地基 |
| 2 | #66 扫雷 | 最简单，正好用来验证框架（网格 + 鼠标 + 计时） |
| 3 | #64 记事本 | 验证键盘/中文输入/文件读写，价值最高 |
| 4 | #63 纸牌 | 验证拖拽与位图资源，纯 UI 活 |
| 5 | #65 录音机 | 卡在声卡采集驱动，等音频通路补完再做 |

### E.3 附带产出

- 纸牌的 52 张牌面资源可复用于将来的"空当接龙/蜘蛛纸牌"，一次做完省后面两次
- 记事本的文本编辑控件（含选区、滚动、光标）做成 `uilib` 的一部分，后面命令行编辑、注册表编辑器、日志查看器都能复用
- 扫雷的网格控件同样进 `uilib`


### E.4 复用 uilib 的延伸应用（用户 2026-12-20 批准一并登记）

| # | 应用 | 程序名 | 状态 | 说明 |
|---|---|---|---|---|
| 68 | 空当接龙 / 蜘蛛纸牌 | `freecell.exe` / `spider.exe` | ⬜ | 复用 #63 的 52 张牌面资源 + 拖拽逻辑，规则另写；纸牌做完后成本很低 |
| 69 | 注册表编辑器 | `regedit.exe` | ⬜ | 左侧树 + 右侧键值表，复用 `uilib` 的列表/树控件；数据来自 `regsvc.exe`（附录 C #C.3） |
| 70 | 日志查看器 | `logview.exe` | 🟡 | 已落地 `logview.c`：枚举根目录 `.TXT/.LOG` 文件，左侧列表 + 右侧只读正文，刷新按钮、↑/↓/Home/End 滚动，状态栏显示文件名与大小；走既有 `f32_readname`。QEMU 实测开窗、列表枚举、正文渲染正常；文件切换选中受测试鼠标偏移（缺陷 #11）影响未点测，`c:\system\logs\` 分目录与 panic/boot/net 分类尚未做 |

排期：放在 #63 纸牌与 #64 记事本之后——它们直接吃这两个的产物（牌面资源、文本控件），先做等于白写一遍。

---

## 附录 F：字库升级（2026-12-20 用户提出）

**用户要求**：把现在的中文字库换成**更完整、更全**的。

登记为台账 **#71~#74**：

| # | 需求 | 状态 | 说明 |
|---|---|---|---|
| 71 | 点阵字库换成 **GBK 全量版**（21003 汉字 + 全角标点） | ✅ | 已接线并实机回归通过：`tools/mkgb18030.py` 渲染 GB18030 双字节全量 → `assets/GB18030.FNT`（21,896 字，788KB；头 `GBF1`，索引 4B/字=码点+字形序号，码点升序）。内核 `cn.c` 读盘解析索引、码点二分查询（优先全量 → 内嵌 cnf → 旧 HZK16 兜底）；`proto.h` 重排字模区（`FONTIDX_OFF 0x3000`/`FONTGLY_OFF 0x19000`/`ARENA_OFF 0xC4000`，堆 20MB 内）；内核 `dwm.c` 把全量索引+字模灌入 dwm 堆；`dwm.exe` `glyph_cn` 改查新堆索引；`mkdisk` 打包 FNT。实机：桌面/任务管理器中文无乱码无错位。注：全量增益（生僻字/繁体）暂无界面入口直测，索引二分链路已由既有字命中验证 |
| 72 | 字库**从内核移出**，改由 `c:\system\fonts\` 加载 | ⬜ | 现状全量字模仍由内核读盘后灌入 dwm 堆（`dwm.c` memcpy 到堆偏移），未独立到 `c:\system\fonts\`；**`dwm.exe` 目前只有 dwm 专用 API，无文件读取通道**，需先补文件读系统调用（内核 + dwm 双侧），再按 `fonts.ini` 加载；多字号/全量+多字号仍受堆容量约束 |
| 73 | 支持**多字号**（12/13/14/15/16） | ⬜ | 采用文泉驿点阵宋体多字号，1280×720 及以上不再"字偏小" |
| 74 | TTF + 抗锯齿渲染（思源黑体/文泉驿正黑，Unicode 全 BMP） | ⬜ | **与 Aero 同批做**：抗锯齿文字依赖逐像素 alpha 混合，与背景模糊/圆角是同一套合成能力 |
| 75 | **跨平台应用兼容：Windows 应用（PE/EXE/DLL）、Linux 应用（ELF）、手机 APK** | ⬜ | ① Windows：PE 加载器补段/重定位/导入表/资源解析 + Win32 API 转发兼容层；② Linux：ELF 加载 + 动态链接器 + Linux 系统调用号/参数翻译到本系统调用；③ APK：ART/Dalvik 兼容层（或容器/模拟器），解析 dex/资源/manifest，对接权限、生命周期、UI/音频/文件通路。前置：独立进程模型 #57、PE 闭环 #40、64 位与 SMP、图形/音频子系统。分阶段：先原生 PE 跑通简单 Win32 程序 → ELF → APK；可参考 Wine / Anbox / 容器的公开思路，底层实现不得照搬 Windows/Android 代码 |

### F.1 现状病灶

| 项 | 现状 | 问题 |
|---|---|---|
| ASCII | `hankaku` 8×16，仅 `0x20~0x7E` | 缺 Latin-1、缺符号区 |
| 中文 | ~~HZK16 GB2312，6763 字~~ **已扩 GB18030 全量 21,896 字（#71）** | 生僻字/繁体可命中；但字模仍经内核灌堆（#72 未做），多字号/抗锯齿未做 |
| 字号 | 只有 16px | 1280 宽下偏小，2K/4K 下更明显 |
| 渲染 | 纯色块贴图，无抗锯齿 | 字边锯齿，观感与 Vista 级目标差距明显 |
| 存放 | 编进内核堆 | 无法扩容，加字库就得改内核镜像布局 |

### F.2 方案对比与选定

| 方案 | 覆盖 | 体积 | 改动面 | 观感 | 选定 |
|---|---|---|---|---|---|
| 现状 HZK16 | 6763 | 260KB | — | 糊 | 淘汰 |
| A. HZK16 GBK 全量 | 21003 | ~500KB | 只换数据 + 索引改双字节 | 略好，字齐 | **先做** |
| B. 文泉驿点阵宋体 12/13/14/15/16 | GB18030 | 每字号 ~400KB，5 档约 2MB | 需多字号选择逻辑 | 明显清晰 | **先做** |
| C. TTF + 光栅器 | BMP 全量 | 字体 3~10MB + 代码 ~30KB | 需 `stb_truetype` 类光栅器、字形缓存、alpha 混合 | Vista 级 | **随 Aero 做** |

**结论**：先做 A+B（低成本、立刻解决"字不全"），C 与 Aero 一起做——先做 C 会返工，因为 `dwm` 的 `TEXT` 命令目前是纯色块，没有逐像素 alpha。

### F.3 实施要点（按顺序）

**第一步：字库移出内核（#72，这是 A/B 的前提）**

1. 新建目录 `c:\system\fonts\`，放点阵字体文件与描述文件 `fonts.ini`
2. `fonts.ini` 字段：`name` / `file` / `cellw` / `cellh` / `baseline` / `cprange`（码点范围）/ `bytes_per_glyph`
3. `dwm.exe` 启动时按 `fonts.ini` 读取需要的字号（16px 常驻，其余按需）
4. 内核只保留"字体服务"接口：`dwm` 通过系统调用向内核申请字形位图？**不**——字体渲染整个归 `dwm`，内核不再持有字模数据
5. 把 `haribote/bootpack.c` 里 `HANKAKU/CNKEY/CNDATA/HZK` 的常量与初始化代码删除，`heap` 占用随之下降（顺带缓解 256MB 卡顿）

**第二步：索引改为 Unicode 码点寻址（#71）—— ✅ 已完成（1.37）**

- 废弃 GBK 区位码两级表，改 `码点 → 字形偏移`（实际落地：`GBF1` 索引每项 4B = 码点 u16 + 字形序号 u16，码点升序，内核 `cn.c` 二分；dwm 堆内同表）
- 用两级页表省空间：`0x4E00~0x9FFF`（CJK 基本区 20992 字）一段索引 = 20992 × 2B ≈ **42KB**；其余区段（标点、全角符号、CJK 扩展 A 可选）按需映射
- ASCII 仍走 8×16 快速路径（单字节，最高位为 0）
- 注：原排期 #71 依赖 #72；实际 B 路线先在内核堆通道上完成 #71 接线，#72（独立到 `c:\system\fonts\`、补 dwm 文件读通道）后置

**第三步：多字号（#73）**

- `dwm` 的 `DWMC_TITLE` 与 `DWMC_TEXT` 增加 `size` 字段（当前 `text[60]` 与颜色已占满，需扩 `struct DWMCMD`，版本号 `DWM_VERSION` 从 `0x0102` 升到 `0x0103`）
- 界面元素分配：标题栏 13px、菜单/任务栏 13px、正文/控制台 16px、桌面图标 13px

**第四步：fallback 链（#71/#74 共用）**

`GBK 全量 → 点阵补充 → Unifont 兜底`，保证任何字符都不出现豆腐块；缺字时记录到 `c:\system\logs\font.log`，便于后续补字。

### F.4 必须一起修的已有缺陷

桌面图标文字与控制台字形存在 **1~2px 叠影**，根因是 `putfonts8_asc` 字模偏移写死。换字库时一并改为按字体头 `baseline`/`cellh` 现算，否则换成新字库后叠影会随字号放大。

### F.5 排期

| 顺序 | 内容 | 依赖 |
|---|---|---|
| 1 | #72 字库移出内核 + `fonts.ini` + 挂 `c:\system\fonts\` | 无（但要先修 8.5 控制台回归，避免两个改动混在一起查不出原因） |
| 2 | #71 换 GBK 全量 + Unicode 索引 | 依赖 1 |
| 3 | #73 多字号（扩 `DWMCMD` 到 `0x0103`） | 依赖 2 |
| 4 | #74 TTF + 抗锯齿 | 依赖 Aero 的 alpha 合成（附录 B 第 3 层） |

**2026-12-20 进展（#71 已完成）**：离线全量字库 `assets/GB18030.FNT`（21,896 字，788KB）+ 码点索引；内核 `cn.c` 索引二分查询、`proto.h` 重排字模区、内核 `dwm.c` 灌堆、`dwm.exe` `glyph_cn` 接新索引、`mkdisk` 打包，两端同版本重编。实机回归：桌面图标/任务管理器中文正常，无乱码错位。遗留：#72 字库未独立到 `c:\system\fonts\`（dwm 无文件读通道）；多字号 #73、TTF #74 未做。

**风险提示**：第 3 步要改 `struct DWMCMD`，等于同时改内核与 `dwm.exe` 两侧，必须两端同版本交付，否则 `dwm` 会读错命令长度直接崩。做法：`DWM_VERSION` 不匹配时 `dwm.exe` 拒绝启动并在屏幕上报错，而不是硬解读。

---


## 附录 H：uilib 全组件矩阵（按模块拆分）

> 用户要求：规划上确保 Windows 常见控件在本库都有对应实现；库不集中在单文件，按职责拆 `uilib.c` / `uilib2.c` / `uilib3.c` / `uilib4.c`。状态：✅ 已实现并接入编译；🟡 部分实现；⬜ 未实现（留后续批次）。坐标一律相对宿主 sheet 缓冲，宿主负责内容/重绘/消息路由，控件只存几何与状态。

### H.1 `uilib.c` — 基础批（已交付）

| Windows 控件 | 结构体 / API | 状态 | 说明 |
|---|---|---|---|
| Button 按钮 | `UI_BUTTON` / `ui_button_init/draw/hit` | ✅ | 普通/热/禁用三态，居中文本 |
| Edit 单行输入框 | `UI_EDIT` / `ui_edit_init/insert_at/backspace/del/left/right/home/end/key/cursor_x/text_w` | ✅ | 光标/插入/退格/删除/方向键/Home/End/像素光标 |
| CheckBox 复选框 | `UI_CHECK` / `ui_check_init/draw/hit/toggle` | ✅ | 勾选态 + 命中切换 |
| ProgressBar 进度条 | `UI_PROG` / `ui_prog_init/set/draw` | ✅ | 总量/当前值 |
| ListBox 单选列表 | `UI_LIST` / `ui_list_init/sel/hit/draw` | ✅ | 单选选中、行高 |
| Clipboard 文本剪贴板 | `ui_clip_set/get` | ✅ | 256B 内部静态缓冲 |
| VScrollBar 垂直滚动条 | `struct SCROLLBAR`（`uiscroll.c`） | ✅ | thumb 几何、拖拽换算、UP/DN/UPTRK/THUMB/DNTRK 命中细分 |

### H.2 `uilib2.c` — 表单批

| Windows 控件 | 结构体 / API | 状态 | 说明 |
|---|---|---|---|
| RadioButton 单选按钮 | `UI_RADIO` / `ui_radio_init/draw/hit/select` | ✅（1.47） | 组内互斥由宿主清同组兄弟；圆点 + 选中内芯 |
| Static 静态标签 | `UI_STATIC` / `ui_static_init/draw` | ✅（1.47） | 左/中/右对齐（`UI_ST_LEFT/CENTER/RIGHT`），可选凹陷框 |
| GroupBox 分组框 | `UI_GROUP` / `ui_group_init/draw` | ✅（1.47） | 标题边框，标题压断顶边 |
| ComboBox 下拉组合框 | `UI_COMBO` / `ui_combo_init/set_sel/toggle_open/hit_field/hit_list/draw` | ✅（1.48） | 下拉单选列表，展开/收起；当前为只读选择，未接可编辑输入 |
| MultiLine Edit 多行文本框 | `UI_MEDIT` / `ui_medit_init/insert_at/backspace/del/left/right/home/end/up/down/enter/key/line_count/draw` | ✅（1.48） | 扁平缓冲按 `\n` 分行，光标行/列、上下翻行、滚动顶行；暂无选区与中文输入法接入 |
| HScrollBar 水平滚动条 | `UI_HSCROLL` / `ui_hscrl_init/set/maxpos/thumb_rect/pos_from_x/draw/hit` | ✅（1.48） | 与 `uiscroll.c` 垂直条对称；命中细分 LEFT/LEFTTRK/THUMB/RIGHTTRK/RIGHT |

### H.3 `uilib3.c` — 视图批

| Windows 控件 | 结构体 / API | 状态 | 说明 / 依赖 |
|---|---|---|---|
| ListView 报告视图（多列） | `UI_LISTVIEW`/`UI_LVCOL` / `ui_lv_init/set_sel/hit/draw` | ✅（1.48） | 列头 + 行项 + 选中高亮；任务管理器/文件管理器列表后续可迁移复用 |
| TreeView 树视图 | `UI_TREE`/`UI_TNODE` / `ui_tree_init/depth/toggle/hit/draw` | ✅（1.48） | 父/子/兄弟链 + 展开/折叠、层级缩进；注册表编辑器左树依赖 |
| TabControl 标签页 | `UI_TAB` / `ui_tab_init/set_cur/hit/draw` | ✅（1.48） | 标签条 + 当前页切换；属性对话框三标签后续可脱内联 |
| CheckedListBox 复选列表 | `UI_CHECKLIST` / `ui_cl_init/hit/toggle/draw` | ✅（1.48） | 列表行内勾选，多选；勾选标志存宿主数组 |
| Splitter 分隔条 | `UI_SPLIT` / `ui_split_init/hit/draw` | ✅（1.48） | 水平/垂直分隔条，命中细带；拖拽位置换算留宿主 |

### H.4 `uilib4.c` — 框体 / 弹层批

| Windows 控件 | 结构体 / API | 状态 | 说明 / 依赖 |
|---|---|---|---|
| MessageBox 模态消息框 | `UI_MSGBOX` / `ui_msgbox_init/draw/hit` | ✅（1.48） | OK / OKCancel / YesNo 三种按钮布局；**模态泵由宿主消息循环驱动**，库只做面板/绘制/命中 |
| FileDialog 打开/保存对话框 | `filedlg.c` / `ui_open_filedlg(mode,doc,max,len,title)` | ✅（1.49） | 目录枚举、目录进入、文件选中、确定/取消；打开 `f32_read_at` 载入共享文档缓冲，保存 `f32_create_at` 写回；已接入记事本打开/保存。枚举/选中/读写闭环待鼠标校准复测；注册表/其他程序通路后续复用 |
| StatusBar 状态栏 | `UI_STATUSBAR` / `ui_sb_init/draw` | ✅（1.48） | 分段窗格，等宽分隔；日志查看器/文件管理器状态栏后续可迁移 |
| ToolBar 工具栏 | `UI_TOOLBAR` / `ui_tb_init/hit/draw` | ✅（1.48） | 扁平图标按钮行 + 热态；图标暂为占位方块 |
| Tooltip 提示气泡 | `UI_TOOLTIP` / `ui_tip_init/draw` | ✅（1.48） | 黄底黑边气泡；悬停延时弹出由宿主控制 |
| TrackBar 滑块 | `UI_TRACKBAR` / `ui_track_init/setval/pos_from_x/draw` | ✅（1.48） | 水平/垂直（`horiz`），取值 min~max；拖动取值换算就绪 |
| Up-Down 微调框 | `UI_UPDOWN` / `ui_updown_init/setval/step/hit/draw` | ✅（1.48） | 上下箭头增减，min/max 钳制 |
| PictureBox 图片框 | `UI_PICTURE` / `ui_pic_init/draw` | ✅（1.48） | 走 `gdi_blit` 位图绘制；透明位可配 |
| PropertyGrid 属性网格 | `UI_PROPGRID` / `ui_pg_init/hit/draw` | ✅（1.48） | 名/值两列，选中高亮；值编辑留宿主 |
| NotifyIcon 托盘图标 | `UI_TRAY` / `ui_tray_init/hit/draw` | ✅（1.48） | 托盘图标占位方块 + 提示文本；右键菜单留宿主 |
| 应用级定时器 SetTimer | `UI_TIMER` / `ui_timer_register/tick/expired` | ✅（1.48） | 轮询式：宿主每系统节拍调 `ui_timer_tick`，到期 `ui_timer_expired` 取走；未挂中断/调度器 |

> 1.48 落地的控件多为**库原语**，结构体/绘制/命中已接入编译链接，暂未挂到具体内置应用界面；下一批可把组合框、多行编辑、列表视图、树、状态栏等接进记事本/注册表编辑器/任务管理器实窗口。FileDialog（1.49）已落地并接入记事本。

> 拆分原则：同一职责的控件进同一文件，避免 `uilib.c` 继续膨胀；新控件先在 `bootpack.h` 登记结构体与 `ui_*_init/draw/hit` 原型，再把 `.obj` 显式加入 `Makefile` 的 `OBJS_BOOTPACK`。
- **2026-12-22 收尾诊断（重要线索）**：`-smp 2`（仅 1 个 AP）**完全稳定** —— AP1 收 2 次 IPI、`tlb=2`、迁移线程 5 个 tick 全跑满、无任何异常；`-smp 3`（2 个 AP）时 AP1 正常、**最后唤醒的那个 AP（id=2）首次 IPI 即挂**；`-smp 4` 亦是「只挂一个、且多为最后/最高 id 的核」。结论方向：故障与 **AP 启动序列 / 0x8000 trampoline 复用 / 多 AP 并发 SIPI** 强相关，而不是 IPI 处理或 iretq 本身；下一轮优先审查 `smp_init` 中每个 AP 的 trampoline 槽位填写与 `ap_ready` 等待是否真的在 SIPI 之间串行，以及各 AP 的 TSS/IST 与 RSP0 是否在 SIPI 前就已落地。

- **BUG-2026-1222-TM（用户上报，待修）任务管理器导致 QEMU 进程整体退出**
  - 现象：1.69 交付版进入桌面后打开「任务管理器」，数秒内 **QEMU 进程直接消失**（不是 guest 复位黑屏，是整个仿真器退出）。
  - 本机复现：`-smp 4 -vga std` + `-serial file:`，1.69 镜像跑到 `BM:enter / BM:i=0x000002fa` 之后 QEMU 即以异常码退出（`rc=0xffffffff`），串口侧没有任何 guest 异常打印，说明**不是内核 panic / 三重故障**，而是仿真器自身挂掉。
  - 已抓到的仿真器侧证据：1.70 调试期间 QEMU 稳定打印内部断言
    `ERROR:accel/tcg/translator.c:435:record_save: assertion failed: (db->pc_second_page != -1)`。
    这是 TCG 在“**往含有已翻译代码的 4KB 页里写数据**”时的失效记录断言（SMC 路径），一旦命中 QEMU 直接 abort。
  - 1.69 结构上正好踩这个点：SMP 跳板代码在 `0x7000`，而**参数块 `0x7EF0`、临时 GDT `0x7E00`、实模式栈 `0x7C00` 全在同一个 0x7000 页内**；每次 `smp_wake_ap()` 填参数块 = 写代码页，多核并发 + 桌面阶段反复调度后随机命中。
  - 1.70 已修（代码就位，尚未交付验证）：参数块 → `0x6EF0`、临时 GDT → `0x6E00`、gdtr → `0x6F30`、实模式栈 → `0x6C00`，全部移出跳板代码页；诊断槽从 `0x7100`（原也在该页）迁到独立固定页 `0xA000`，并在 `smp_trampoline_reserve()` 里把 `0x1000~0xAFFF` 整段钉住。
  - 复测口径（1.70 跑通后第一件事）：4 核进桌面 → 打开任务管理器 → 停留 60 秒，期间反复点刷新/切标签；判据是 QEMU 进程存活 + 串口无 `record_save` 断言。
  - 若 1.70 修完仍复现，则按**任务管理器自身缺陷**查，重点：`tm2.c` 遍历任务/线程表时的数组越界（`MAX_TASKS`、`tasks[]`）、空 `sel` 解引用、以及列表刷新时对已销毁窗口的重绘。

## 1.71 CPU 使用率统计（任务管理器：每核 + 每进程）

用户要求：任务管理器里能看到各个 CPU 的使用情况，进程栏能看到每个进程的 CPU 使用率。

### 新增 `cpustat.c`（内核侧采样）
- 采样时钟：BSP 走 PIT（`inthandler20` 每 tick 调 `cpustat_tick_bsp()`），AP 走 LAPIC timer（`smp_timer_tick` 里调 `cpustat_tick_ap(idx, busy)`，busy = 该核 `cur_thread >= 0`）。
- 窗口：`CS_WINDOW = 100` tick ≈ 1 秒；窗口满时把 `busy/total*100` 锁存到百分比数组，累加器清零。所以启动后约 1 秒才有第一个非零值。
- 进程口径：tick 时刻 BSP 上的当前任务（`task_now()`）计 1 tick；idle 任务（新增全局 `task_idle_task`，在 `task_init` 里赋值）不计忙时，任务管理器进程页显示为 `Idle`。
- API：`cpustat_cpu_pct(i)` / `cpustat_cpu_ticks(i)` / `cpustat_ncpu()` / `cpustat_total_pct()` / `cpustat_task_pct(pid)` / `cpustat_is_idle(pid)`。
- **强制约束（踩坑）**：统计块**必须放在固定物理页 `0x0000B000`**（`CS_BASE`），不能放 `.data/.bss`。放在内核镜像里时，每次 tick 的写入落进"含已翻译代码的 4K 页"，QEMU TCG 直接 `record_save` 断言 / 进程退出（与 0x7100 诊断槽同一个坑）。`smp_trampoline_reserve()` 的钉住范围已从 `0x1000~0xafff` 扩到 `0x1000~0xefff`（guard 160 次），保证 `0xb000~0xefff` 不被分配器拿走。
- 就绪保护：块内用魔数 `0x43530001` 标记初始化完成，未初始化时两种 tick 入口直接返回，避免早期 tick 写垃圾。
- 副作用：内核从 564,908B 缩到 552,308B（统计块搬出 `.data`）。

### `tm2.c`（任务管理器界面）
- 进程页：新增 `CPU%` 列（x=240），列位置整体右移——`PPID 64`、名称 `100`、`CPU% 240`、`PID` 列仍是 22、优先级 `296`、状态 `352`、类型 `424`、命令行 `500`。百分比 ≥60% 红、≥25% 橙、其余灰；空名任务显示 `Idle`。
- 性能页：`CPU CORES` 面板，7 个一行、最多 14 个，每格画出核号 + 百分比 + 随占用变色的进度条；`cpustat_cpu_pct()` 返回 -1 的核显示灰色 `offline`。总 CPU% 折线改由 `cpustat_total_pct()` 提供（原来的 `g_loop_cnt` 反推法弃用）。
- 面板布局：标题 `T2_CY+292`，格子上沿 `T2_CY+310`，两行到 `T2_CY+436`，仍在内容区 `T2_H-32` 以内。

### 本轮结论（稳定性）
- 4 核仍在 AP 唤醒阶段卡 splash（上一轮遗留 `smp_udelay` 空转 + 后两个 AP 未落地），所以 **`run.bat` 已改为 `-smp 1`**；单核下 SMP 自测跳过，桌面与任务管理器正常。
- QEMU 11.2.0 在"进桌面后持续刷新"阶段仍会随机以 `rc=0xffffffff` 整体退出（`BUG-2026-1222-TM`，1.69 交付版同样复现，与是否打开任务管理器无必然关系）。已确认与 monitor 无关；`cpustat` 搬到固定页后崩溃概率下降但未归零，下一轮继续查（方向：sheet/dwm 刷新路径的大块 VRAM 写、以及是否仍有数据落在代码页）。
- 交付：`E:\OSDev\myos\myos.img`（201,326,592B）与 `haribote\SystemKernel.exe`（552,308B）；`mkdisk.py` 的内核扇区上限从 1100 放宽到 1140（内核 0x10000 起、终点 0x9A000，仍在 EBDA 0x9FC00 之下）。
