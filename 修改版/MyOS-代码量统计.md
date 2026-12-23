# MyOS 代码量统计

> 统计时间：2026-12-23（32 位 **Alpha 1.79** / 64 位 **Alpha 1.81** 之后，每轮结束自动刷新）
> 源码根目录：`E:\OSDev\myos\haribote`（内核 + 内联 UI）、`E:\OSDev\myos\dwm`（合成器）、`E:\OSDev\myos\tools`（打包/调试脚本）
> 口径：含空行、注释的原始行数；仅统计手写源码与脚本，**不含**编译中间产物（`.gas/.obj/.lst/.map/.bim/.hrb` 等）。
> **口径修正（1.79 起）**：旧版用 `Measure-Object -Line` 统计，该命令**不计空行**，比真实行数低约 20%。64 位一节已按逐文件 LF 计数重算（1.78 的 10,634/68 作废）；32 位各表仍为上轮口径，待 32 位线下次刷新时一并重算。

## 一、总量

| 分类 | 文件数 | 行数 |
|---|---:|---:|
| 内核源码（haribote：C / 头文件 / 汇编） | 92 | 54,282 |
| 合成器源码（dwm：C） | 1 | 1,192 |
| 内核本体小计（32 位主线） | 93 | 55,474 |
| 64 位试验内核（`E:\OSDev\myos64`：C / 头文件 / 内核与用户态 nasm 汇编 / 构建脚本） | 76 | 16,192 |
| 配套工具脚本（Python，剔除 `_*.py` 一次性补丁） | 60 | 4,462 |
| **合计** | **229** | **76,128** |

> 若只算纯手写业务代码（剔除工具脚本里的一次性调试/补丁脚本），内核本体约 **5.02 万行**（32 位）。

## 二、内核源码明细（haribote）

| 类型 | 扩展名 | 文件数 | 行数 |
|---|---|---:|---:|
| C 源文件 | `.c` | 82 | 51,033 |
| 头文件 | `.h` | 4 | 2,015 |
| 汇编 | `.nas` | 6 | 1,234 |
| **小计** | — | **92** | **54,282** |

### 汇编清单（6 个，共 1,234 行）

| 文件 | 行数 | 职责 |
|---|---:|---|
| naskfunc.nas | 753 | C 接口桩（任务切换、中断接口、9 个通用异常入口、DllMain stdcall 桩、SMP IPI 入口 `_asm_inthandler80/81/82/ff`、`_xchg32`/`_smp_invlpg`/`_smp_tsc`/`_smp_ctx_switch`/`_smp_cpuid`，1.73 新增 FPU/SSE 五桩 `_asm_fpu_enable/_asm_fxsave/_asm_fxrstor/_asm_fpu_getcw/_asm_fpu_setcw`，全部用 DB 字节发新指令） |
| asmhead.nas | 233 | 32 位启动头（进入保护模式、内核搬运——1.65 起按实读扇区数计算长度，不再硬编码 512KB） |
| ipl32.nas | 115 | 二级引导（1.65 起把实读扇区数存到 0x0500 供 asmhead 计算搬运长度） |
| mbr.nas | 59 | 主引导记录 |
| alloca.nas | 13 | 栈帧辅助 |
| smp_tramp.nas | 61 | AP 唤醒 trampoline（4096B blob：实模式→保护模式→`RETF` 进内核 C 入口） |

### 头文件清单（4 个，共 1,972 行）

| 文件 | 行数 | 说明 |
|---|---:|---|
| bootpack.h | 1,431 | 主头文件（全局结构、接口声明、uilib2/3/4 控件结构体/原型、FileDialog/异常入口/DllMain 桩原型、SMP 拓扑/作业队列原型） |
| lang.h | 437 | 语言表接口 |
| dwm_proto.h | 96 | dwm 堆内布局 / 协议结构 |
| cnfont.h | 8 | 中文字体接口 |

## 三、C 文件行数 Top 10（haribote）

| 排名 | 文件 | 行数 | 主要职责 |
|---:|---|---:|---|
| 1 | bootpack.c | 7,874 | 主循环、桌面、开始菜单、登录、全局鼠标、电源对话框 |
| 2 | console.c | 2,940 | 控制台命令、SMB/SSH 命令、系统调用 |
| 3 | **smp.c** | **2,834** | ACPI/LAPIC → trampoline/INIT/SIPI → 每核 TSS → 跨核调用 → 并行归约 → AP 线程调度 → 拓扑/工作队列/运行队列 → 每核 LAPIC timer 抢占 → PIT 延时 → LAPIC 标定 → 每线程 FPU/SSE 现场 |
| 4 | ui2.c | 2,502 | 磁盘 / 时间 / 控制面板 / 设备 / 网络 / 注册表等窗口 |
| 5 | ui.c | 2,370 | 文件管理器、运行框、属性框（含常规/安全/详细信息标签页）、复制粘贴 / 重命名 |
| 6 | file.c | 1,761 | FAT32、路径解析、LFN、复制 / 改名 |
| 7 | net.c | 1,560 | 网卡、ARP / IP / UDP / TCP 栈 |
| 8 | user.c | 1,441 | 用户 / 账户 / 权限、注销、登录与电源全屏遮罩 |
| 9 | netapp.c | 1,315 | 网络应用（SMB / HTTP 等） |
| 10 | dwm.c | 1,162 | 内核侧 dwm 命令下发与灌堆 |

> `smp.c` 已随 1.70~1.78 的 SMP/分页/多核动态化工作长到 **2,834 行**（1.69 的 2,010 → 1.72 的 2,546 → 1.73 的 2,673 → 1.76 的 2,744 → 1.78 的 2,834），稳居 Top10 第 3 位；`part.c` 1,034 行在第 11。任务管理器相关：`tm2.c` 798 行、`cpustat.c` 212 行。
> uilib 库原语未进 Top10：`uilib.c` 426、`uilib2.c` 761、`uilib3.c` 461、`uilib4.c` 648 行；`pe.c` 687、`filedlg.c` 265、`note.c` 228、`logview.c` 260、`calc.c` 294、`exc.c` 74 行亦未进 Top10；1.78 新增的 `atapi.c` 393、`iso.c` 400、`cdrom.c` 332 行也都在 Top10 之外。合成器 `dwm/dwm.c` 1,192 行单列，未计入上表。

## 四、工具脚本说明（59 个，共 4,300 行）

`E:\OSDev\myos\tools` 下的 Python 脚本可分为三类：

- **打包 / 镜像脚本（维护性）**：`mkdisk.py`、`mkiso.py`、`mklang.py`、`mkime.py`、`mkdll.py`、`mkfont.py`、`mkcnfont.py`、`mkjpg.py` 等。
- **一次性补丁 / 校验 / 调试脚本**：`px32*.py`、`qmp*.py`、`ntfsdbg*.py`、`fix_*.py`、`verify_*.py`、`chk*.py`、`wavcheck*.py` 等，多为开发期临时使用。
- **资源 / 字体 / 颜色转换脚本**：`add_assets.py`、`addcolors.py`、`convcol.py`、`ppm2png.py`、`dump_glyph.py` 等。

## 五、备注

- 行数为含空行、注释的原始统计；不同统计工具（如 `Measure-Object -Line`）可能因空行处理略有出入，本表以逐文件 `Get-Content` 计数为准。
- 本轮（Alpha 1.50，地基第一批）：
  - PE 加载器加固（`pe.c`）：补按序号导出/导入、资源三级目录解析（`pe_find_resource`）、导入/重定位 RVA 越界守卫。
  - 异常崩溃回收骨架：新增 `exc.c` 与 `naskfunc.nas` 9 个通用异常入口；注册 #0/#3/#6/#7/#8/#9/#0A/#0B/#0E 到统一分发；ring3 崩溃任务移出调度队列并记录串口/LOG，复用 end_app 退出；ring0 内核态异常走 `log_dump` 后停机，不再整机死锁。
  - 内核编译链接通过，QEMU 冒烟进登录屏、串口无 panic、中文显示正常。
- 本轮收尾修补（Alpha 1.51）：修复 `sound.c` 延时函数误用 `task_sleep(struct TASK*)`（把毫秒数当任务指针传，潜在崩溃点），改为基于 100Hz 节拍 `tick10_get()` 的等待 + `io_hlt()` 让出 CPU；`note.c` 补 `#include <stdio.h>`，消除 `sprintf` 隐式声明。编译链接通过，QEMU 32 位冒烟进登录屏、串口无 panic、中文显示正常；剩余告警均为未使用变量/静态函数，不影响运行。
- 本轮（Alpha 1.53，PE 闭环续作）：① **DllMain 入口调用**——EXE 导入绑定成功后、ring3 入口前，stdcall 桩 `pe_call_dllmain` 调各 DLL 入口（`hinst=img, reason=1=DLL_PROCESS_ATTACH, reserved=0`），空入口/RVA 越界跳过；② **导入递归 + 环/深度防护**——`pe_load_module` 映射后递归绑定本 DLL 自身导入表；`PE_MOD` 加 `loading/bound`，同名正在加载判环（A→B→A 失败），深度上限 `PE_MAXDEPTH=8`，超限返回 -12。编译链接通过，QEMU 冒烟进登录屏、DWM 合成器上线、串口无 panic。
- 本轮（Alpha 1.54，64 位 SMP 续作）：① 每核私有区 `struct percpu`（按初始 APIC id 索引），BSP/AP 经 MSR `IA32_GS_BASE=0xC0000101` 置 `%gs` 基址，`this_cpu()` 回读，BSP 自检 `gs_apic=0`；② 基础 irqsave 自旋锁 `smp_lock/smp_unlock`（`cli`+`xchg` 自旋，解锁 `sti`，暂不支持嵌套）；③ AP 入口补 `lapic_init()` 使能自身 LAPIC SVR/TPR。`build.ps1` 编译链接通过，QEMU `-smp 4` 实测 3 AP online、`kernel alive`、无 exception。
- 本轮（Alpha 1.55，64 位每核 TSS + IST 故障栈）：C 侧重建扁平 GDT（保留原有代码/数据选择子），为每核构建 16 字节 64 位 TSS 描述符（`struct tss64`：RSP0/RSP1/RSP2 + IST1–7），BSP/AP 分别 `lgdt` 后 `ltr`；BSP RSP0=0x200000，AP RSP0=各自 16KiB 堆栈顶；每核另分配 16KiB IST1 专用故障栈，`#DF`（向量 8）IDT 门切到 IST1。排查并修掉两处根因：① `gdtr` 伪描述符缺 `#pragma pack`，u64 基址被 6 字节对齐填充挤偏，lgdt 取错基址；② TSS 描述符访问字节误用 0x99（S=1 代码/数据段），应为 0x89（S=0 系统段、type=0x9 可用 64 位 TSS）。`build.ps1` 编译通过，QEMU `-smp 4` 实测 3 AP online、`kernel alive`、无 exception。
- 本轮（Alpha 1.56，64 位帧缓冲接通）：实模式经 INT 10h 探测 VBE（0x4F00/0x4F01/0x4F02，模式 0x105=1024×768×8）并切 LFB，几何块写到物理 0x600；新增 `fb.c`/`fb.h` 清屏、8×16 ASCII 字形逐像素渲染、满屏上滚一行；`vga.c` 改 LFB/0xB8000 双路兜底；`build.ps1` 由 32 位 `hankaku.bin` 生成内嵌字形头。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception，截图核对 LFB 渲染正常。尚缺桌面/窗口/任务栏/键鼠输入。
- 本轮（Alpha 1.57，32 位主线小修）：① 修复计算器等普通窗口标题栏被自身整窗 `boxfill8` 覆盖的问题（缺陷 #12）——DWM 模式标题栏画进与应用共享的同一表面，`calc.c` 背景填充改为从标题栏条带（y=0..21）下方开始，读数框同步下移避开 chrome；② 加固 `calc.c` 数字解析（跳过 '.' 等非数字位，避免污染累加值）；③ 修复记事本保存状态提前置“已保存”（缺陷 #14）——`filedlg.c` 增加写回/读取结果返回（成功/取消/失败），`note.c` 改为轮询对话框结果、写回成功后才置“已保存”，取消或失败不再冒充已保存。编译链接通过，QEMU 256MB 冒烟进登录屏、DWM 合成器上线、串口无 panic/exception。
- 本轮（**Alpha 1.65，32 位 SMP 地基**）：新增 `smp.c`（617 行）与 `smp_tramp.nas`（70 行 / 4096B blob），改 `naskfunc.nas`（+48 行 IPI/异常桩）、`dsctbl.c`（0x80/0x81/0xFF 门）、`bootpack.c/h`、`Makefile`、`asmhead.nas`、`ipl32.nas`。内容：ACPI RSDP→RSDT→MADT 解析（memtest 之前）、LAPIC 接管、实模式 trampoline + INIT/SIPI 唤醒 AP、per-CPU 表与私有栈、IPI 0x80/0x81/0xFF、`smp_lock/unlock`；并修掉 **asmhead 硬编码 512KB 内核搬运长度**（内核涨到 530KB 后尾部 blob 不搬入，AP 实际执行零字节）。实测 `-smp 4`：4 核 online、3 个 AP 各 1 次 IPI + 1 次 TLB 回环，登录屏/桌面正常。
- 本轮（Alpha 1.58，64 位地基续作）：① 堆空闲块前向合并——`kfree` 回收入链时与物理相邻后续空闲块合并，消除相邻碎片（无 footer/后向指针，前一邻居暂不反向合并）；② IPI 骨架——固定向量 `0x80` 重调度 / `0x81` TLB shootdown，IDT 分发改为向量 `≥0x80` 走 `apic_irq_handler()`（记账 `percpu.ipi_count` 后 EOI），不再误入异常停机路径；`smp_broadcast_resched()` 向在线 AP 发重调度 IPI。**活探测未开**：AP 切开中断并由 BSP 主动 ping 时早期中断上下文不稳、QEMU 二次复位，活动回环探测已禁用，AP 仍 `cli/hlt` 空转；待硬化每核栈/共享 IDT-GDT/TSS-IST/EOI 后再启用回环验证（台账 #10）。`build.ps1` 编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception。32 位主线本轮未重建，仍为 1.57。
- 本轮（Alpha 1.59，64 位地基加固）：① 堆分配器改隐式空闲链表双向物理相邻合并（`mm.c`：块头记录 `prev_size` 支持反向合并，后继/前驱空闲块均并入），补 `mm_heap_stats()` 已分配字节/已用块/空闲块统计 API；② ISR 桩硬化（`asm64.asm`）——`isr_common` 完整保存/恢复易失 + 非易失寄存器，修正 16 字节栈对齐，为 AP 开中断铺路；③ ACPI 拓扑枚举补强（`acpi.c/.h`）——每 CPU 记录 ACPI processor id / flags，预留 package/core/SMT 层级字段与兄弟关系槽位。`build.ps1` 编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、无 exception；post-SMP 堆统计 7 块 / 114,688 字节与 AP 栈 + IST 故障栈占用吻合。32 位主线本轮未改源码，保持 1.57 基线。
- 本轮（Alpha 1.60，64 位 SMP 活闭环打通）：① AP 入口显式 `lidt` 共享 IDT（AP 复位 IDTR base=0、不继承 BSP IDTR），新增 `idt_reload()`；② AP 空闲改 `cpu_idle()`（sti/hlt），修正 `cpu_halt()` 的 `cli` 在 AP 空闲循环里屏蔽 IPI 的根因；③ `lapic_send_ipi` 改边沿触发（去掉 level/trigger 位）；④ BSP 在线后发 `LAPIC_VEC_RESCHED` IPI 回环，读回各 AP `percpu.ipi_count=1`，ICR→LAPIC→IDT→handler→EOI 全路径验证。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。32 位主线未改源码，保持 1.57 基线。
- 本轮（Alpha 1.61，64 位 TLB shootdown 原语骨架）：percpu 加 `shootdown_vaddr` 待处理槽 + `tlb_shootdowns` 计数；0x81 handler 读本核槽位 `invlpg_page(vaddr)` 远端 invalidate 并记账（新增 `invlpg_page` 汇编桩）；新增 `smp_shootdown_ipi(apic_id, vaddr)` 先写目标槽再发 0x81 IPI；回环实测各 AP `tlb_shootdowns=1`、探针 vaddr `0xdead0000` 一致。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。32 位主线未改源码，保持 1.57 基线。
- 本轮（Alpha 1.62，64 位分核调度骨架）：新增 `sched.c`/`sched.h`——任务描述符 `struct task`（tid/state/cpu/priority/stack_top/entry/链表），状态 `TASK_RUNNABLE/RUNNING/IDLE`；per-CPU 运行队列（按 APIC id 索引）+ 每核 idle 任务兜底；队列 API `sched_enqueue/dequeue/pick_next/idle_task/runnable_count`，pick-next 取就绪队首、空则回落 idle；启动注册 4 核运行队列与 idle 任务并串口打印各核 runnable 计数。上下文切换桩（栈/寄存器保存恢复）、真正可调度任务、跨核迁移待下一层接入。编译链接通过，QEMU `-smp 4` 冒烟 3 AP online、`kernel alive`、20s 无二次复位/exception。32 位主线未改源码，保持 1.57 基线。
- 本轮（Alpha 1.63，64 位调度上下文切换桩 + 内核线程切换跑通）：`asm64.asm` 新增 `task_switch(prev,next)`——保存 `rbx/rbp/rsi/rdi/r12~r15`、写回 prev 栈顶、加载 next 栈顶、恢复寄存器后 `ret`；`sched.c` 补 `current[MAXCPU]` 当前任务、`sched_bind_current`/`sched_switch_to`/`sched_yield`，`sched_create_task` 分配 16KiB 私有栈并构造初始帧（栈顶压 entry 与八个被保存寄存器零槽）；`kmain.c` 绑定 BSP main task、创建 worker 内核线程，主循环 `pick_next` 取就绪任务切换。实测 worker 入口被进入，`worker tick 1~5` 多轮往返切换正确，无 EXCEPTION/FAULT/TRIPLE，20s 长稳无二次复位。32 位主线未改源码，保持 1.57 基线。
- 遗留与阻塞：真正独立地址空间隔离需分页（9.2 PAE/64 位）；崩溃任务映像/窗口/定时器完整回收待补；PE 闭环差 Win32 API 转发子集与原生 PE 真机回归；SMP 上下文切换桩与首个可调度内核线程已落地（1.63），待做跨核迁移、0x80 重调度 IPI 联动、批量页表项 shootdown 列表、拓扑层级映射；IRP 兼容层、PAE/64 位、显示/音频抽象层属后续大批次。
- 64 位试验内核（`E:\OSDev\myos64`，29 文件 / 2,777 行，不含 obj/ 下生成头）本轮进展：长模式切换、4 级页表（1GB 大页恒等映射 0–4GB）、64 位 IDT、FPU/SSE、物理帧位图 + 堆分配器、ACPI MADT 枚举；SMP AP 唤醒已打通（3 AP online），1.54 落每核 `%gs` 私有区/基础自旋锁/AP LAPIC 使能，1.55 落每核 64 位 TSS + IST1 故障栈，1.56 接通 VBE 帧缓冲（LFB 出字 + 控制台上行滚动，截图核对正常），1.57 堆补隐式头空闲链表（首次适配 + kfree 回收入链），1.58 补堆相邻空闲块前向合并 + 固定向量 IPI 骨架（0x80 重调度/0x81 TLB shootdown，IDT ≥0x80 分发到 handler 并 EOI，`ipi_count` 记账），1.59 堆改双向物理相邻合并 + 碎片统计 API、ISR 桩寄存器保存与栈对齐硬化、ACPI 拓扑字段预留，1.60 AP 开中断 + IPI 活闭环打通（AP 自行 lidt 共享 IDT、sti/hlt 空闲，BSP ping 回环各 AP `ipi_count=1`），1.61 落 0x81 单页远端 `invlpg` TLB shootdown 骨架，1.62 落分核调度骨架（任务描述符 + per-CPU 运行队列 + idle 兜底 + pick-next），1.63 落调度上下文切换桩 + 可调度内核线程（`task_switch` 保存/恢复寄存器与栈、私有栈初始帧，worker 与 BSP 往返切换回环验证通过，`worker tick 1~5`）。遗留：跨核迁移、0x80 重调度 IPI 联动、批量页表项 shootdown 列表、拓扑层级映射；桌面/窗口/合成器/键鼠输入/应用模型待做。
- 本轮（Alpha 1.67，64 位 4KB 分页地基）：新增 `paging.c`（658 行）+ `paging.h`（78 行）——`pg_map/pg_unmap/pg_protect/pg_translate`（4K 粒度、1G→2M→4K 按需拆分、本地 invlpg + 内核共享页表跨核 shootdown）、`struct addrspace` 独立地址空间（用户区 PML4 slot 1 = 512GB–1TB，内核 0–4GB 恒等映射共享；`PG_OWNED` 软位回收自有帧）、`pg_try_begin/pg_try_resume` 汇编 setjmp/longjmp + `pg_probe_write` 受控缺页恢复（cr2 范围自证，故障路径不打印）；`mm_reserve_range` 把堆 64–128MB 从帧位图钉死；`uptr` 改 64 位（LLP64 截断修正）；`head.asm`/`trampoline.asm` 进 C 入口补返回地址槽修正 RSP 对齐（MSVC movaps #GP）。启动自检四项（拆页读写、恒等映射完好、unmap+#PF 恢复、独立地址空间+同帧双 VA 别名）在 `-smp 1/2/4` 全 PASS、各 35s 零异常。
- 本轮（Alpha 1.68，64 位 ring3 + 系统调用地基）：新增 `user.c`（280 行）+ `user.h`（34 行）——GDT 追加 DPL3 用户段（`0x28` 代码 / `0x30` 数据，TSS 区后移到索引 7）、汇编 `enter_user` 与 `int 0x40` 专用桩 `isr_syscall`（IDT 该向量 0xEE DPL3）、`syscall_handler`（write/exit/yield/gettid）、`pg_user_range` 用户指针逐页校验、CPL3 故障 `user_fault_exit` 只杀任务、`sched_create_user_task`/`sched_exit_current`（CR3 + TSS.rsp0 随任务切换、地址空间在退出时销毁、描述符走每核 zombie 延迟释放）、`sched_user_tick_count` 统计落在 CPL3 的抢占次数、`IPI_RET` 支持 5 帧用户返回；`mbr.asm` 装载窗口 256→1024 扇区（内核 `.data` 越过 0x30000 后旧窗口会把全部全局变量丢掉，表现为串口零字节 + 三重故障）。三个用户任务（正常 syscall / 故意 #PF / 用户态长循环）在 `-smp 1/2/4` 全 PASS：`syscalls=5 faults=1 exits=2 badptr=1 ring3ticks=17~18`。
- 本轮（Alpha 1.69，64 位 FPU/SSE 上下文隔离）：`struct task` 末尾加 `fpu/fpu_raw`（512B FXSAVE 区，16B 对齐），`isr_lapic_timer` 与 `isr_syscall` 桩内成对 `fxsave/fxrstor`（用按 APIC id 索引的全局 `fpu_slot[256]`，避开 `%gs` 偏移），新增 `SYS_FPU0` 直接从 FXSAVE 镜像读回 XMM0；两个用户任务各种不同 magic（1.0 / 3.0）各 yield 50 次后仍读回自己的值（`exitbad=0`）；顺带修掉"用户栈 8KB 只映射 1 页"（`err=6 cr2=栈顶-8`）。`user.c` 280→370、`asm64.asm` 703→742、`sched.c` 650→672。
- 本轮（Alpha 1.70，64 位进程模型）：用户程序改为真 nasm 源码 `user/pN_*.asm`（8 文件 199 行）并由 `build.ps1` 汇编成 `user_progs.h` 表；`paging.c` 710→831（`as_va_alloc` bump 分配器 + 保护洞、`as_region` 记账合并、`as_region_flags`、`as_clone` 全量复制）；`sched.c` 672→740（`TASK_BLOCKED`、`sched_wait_child`、退出时向 parent 交状态并唤醒、`sched_create_user_task_rax`）；`user.c` 370→413（表驱动 `load_image`、按需分页 `user_demand_fault`、`SYS_FORK/EXEC/WAIT`）；`asm64.asm` 742→778（`enter_user_rax`、`syscall_frame_rip/rsp` 发布、`isr_common` 返回路径按 CPL 分支修 ring3 帧 `#GP`）；`idt.c` 144→150（CPL3 #PF 先试按需分页）。实测 `-smp 1/2/4` 全 PASS：`syscalls=118 faults=1 exit0=6 exitbad=1 badptr=1 fork=1 exec=1 wait=1 demand=1 ring3ticks=62~65`。- 本轮（Alpha 1.71，64 位 COW）：`paging.c` 831→958（`PG_COW` 软位、`u16` 帧引用计数表 `cow_ref` 懒分配、`pg_release_frame` 统一回收路径替换 `pg_free_subtree` 的三处直 free、`pg_query`、`pg_cow_break` 写时私有化、`as_clone` 由复制改为共享 + 父侧降权）；`user.c` 413→423（`user_demand_fault` 拆保护/缺页两路、`n_cow` 计数、spawn 扩到 8 个程序、判据加 `cow>=2 && exit0>=7 && exitbad==2 && fork>=2`、汇总行加 `frames=`）；`user.h` 47→48；新增 `user/p8_cow.asm`（56 行，父子各写同一页验证隔离）。实测 `-smp 1/2/4` 全 PASS：`syscalls=123 faults=1 exit0=7 exitbad=2 badptr=1 fork=2 exec=1 wait=1 demand=1 cow=2 ring3ticks=61~65 frames=16898`。

- 本轮（**Alpha 1.70~1.72，32 位 4 核复活**）：`smp.c` 1,835 → **2,546 行**（+711），新增 `cpustat.c` 212 行，`tm2.c` 长到 777 行，`about.c`/`bootpack.c`/`ui2.c` 只改版本串。主要改动：PIT ch2 自由运行延时替掉冻结的 RDTSC、INIT deassert、抢占后补 `io_sti()`、`smp_timer_calibrate()`（LAPIC 1GHz ±0.01%）、迁移/均衡测试解耦与 N/A 约定、任务管理器每核面板与进程页改 GDI 绘制（修 8bpp 索引色、格子高度、数字缓冲残字）。内核 `SystemKernel.exe` 552,468B，镜像 192MB。

- 本轮（**Alpha 1.73，32 位 FPU/SSE 现场保存**）：`smp.c` 2,546 → **2,673 行**（+127：`struct SMPTHREAD` 加 `fpu`、静态池 `smp_fpu_pool[MAX][528]`、`smp_fpu_area_init`、`smp_thread_yield`、4 处切换点补 `fxsave/fxrstor`、`smp_fpu_test`/`smp_fpu_worker`、诊断槽 46/47/48）；`naskfunc.nas` 663 → **718 行**（+55：`_asm_fpu_enable`/`_asm_fxsave`/`_asm_fxrstor`/`_asm_fpu_getcw`/`_asm_fpu_setcw` 五桩 + GLOBAL 导出）；`bootpack.h` 1,354 → 1,359；`about.c`/`bootpack.c`/`ui2.c` 只改版本串。内核 `SystemKernel.exe` 552,468B → **557,556B**，镜像 192MB（kernel 1089 sectors @LBA4100）。

- 本轮（**Alpha 1.74，32 位任务级 FPU/SSE 现场 + TS/#NM**）：`mtask.c` 约 330 → **416 行**（+86：`task_fpu_default`/`task_fpu_release`/`task_fpu_restore_now`、`task_alloc` 现场分配、`task_switch`/`task_sleep` 成对 fxsave/fxrstor、`task_fpu_test` 自测与两个测试任务）；`exc.c` 84 → **86 行**（vector 7 惰性路径：清 TS + 恢复镜像 + 重执行）；`bootpack.h` 1,359 → **1,381 行**（TASK 加 `fpu`/`fpu_raw`、两个原型）；`bootpack.c` 7,840 → 7,844（`asm_fpu_enable` + 自测调用）；`console.c`/`dwm.c`/`net.c`/`netcheck.c`各 +1~2 行（入口清 TS）。内核 `SystemKernel.exe` 557,556B → **558,628B**。

- 本轮（**Alpha 1.77，32 位每任务地址空间内核设施**）：`pg.c` 347 → **618 行**（+271：`pg_as_new` 复制内核目录、`pg_as_map4k`/`pg_as_unmap4k`/`pg_as_probe`/`pg_as_free`/`pg_as_use`、私有页表 `pg_as_pt`、用户窗口 `0x20000000`、`pg_as_selftest` 同 VA 双目录隔离自测）；`mtask.c` 987 → **998 行**（`task_set_pd()` 写 `tss.cr3`）；`bootpack.h` 1,421 → **1,431 行**（pg_as_* 与 `task_set_pd` 原型）；`bootpack.c` 7,865 → **7,866 行**（`pg_enable` 成功后接 `pg_as_selftest()`，版本串 1.76→1.77 共 4 处）；`about.c`/`ui2.c` 只改版本串（1 + 2 处）。`SystemKernel.exe` 564,799B → **566,708B（1,107 sectors，上限 1,140）**；内核本体 88 文件 51,562 行 → **88 文件 51,855 行**。

- 本轮（**Alpha 1.76，32 位分页底座 identity map**）：新增 `pg.c` **347 行**（页目录/页表构建、4KB 与 4MB PSE 映射、`pg_enable`/`pg_probe`/`pg_map_user`/`pg_unmap_4k`/`pg_restore_4k`/`pg_fault`/`pg_selftest`）；`memory.c` 192 → **199 行**（`memman_alloc_high_4k` 从最高空闲块尾部切 4K 页、4K 向下对齐、块用尽删表项）；`naskfunc.nas` 718 → **753 行**（`_load_cr2/_load_cr3/_store_cr3/_load_cr4/_store_cr4/_asm_paging_on`）；`mtask.c` 967 → **987 行**（`task_init` 逐槽写 `tss.cr3`、新增 `task_set_cr3_all`）；`smp.c` 2,673 → **2,744 行**（`struct SMPCPU` 加 `pg_on`、`smp_tss_setup` 写 `cr3`、`smp_ap_idle` 晚加入分页、新增 `smp_tss_set_cr3_all`）；`exc.c` 加 `#PF` CR2/errc 解析与 `pg_fault` 记账；`net.c` 1,555 → **1,560 行**（修网卡守护任务 level 2 饿死内核任务的 bug）；`bootpack.c` 7,852 → **7,865 行**（`smp_init` 后接 `pg_init/pg_enable/pg_selftest` 与版本串）；`bootpack.h` 1,398 → **1,421 行**；`Makefile` 加 `pg.obj`；版本串 `Alpha 1.75`→`Alpha 1.76`（`about.c` 1 处、`bootpack.c` 4 处、`ui2.c` 2 处）。`SystemKernel.exe` 562,136B → **564,799B（1,104 sectors，上限 1,140）**；内核本体合计 87 文件 51,051 行 → **88 文件 51,562 行**。

- 本轮（**Alpha 1.75，TASK 级 per-CPU 运行队列 + 跨核迁移**）：`mtask.c` 416 → **967 行**（+551：`struct TASKCPU` 每 CPU 一张 10 级队列；`task_alloc_high` 让队列块从高端堆取，避免吃掉低端 0xA000 诊断页；`task_local_cpu`/`task_add`/`task_remove`/`task_sub_l`/`task_next_l`/`task_peek_l` 全部改成按 CPU 记账；`task_run_cpu`/`task_cpu_take`/`task_switch_cpu`/`task_steal_l`/`task_take_l`/`task_to_idle` 负责跨核派发、偷取与回 idle；`task_smp_test` 自测占槽 54~63，当前默认编译关闭）；`bootpack.h` 1,381 → **1,398 行**（`TASK_MAX_CPU`、`struct TASKCPU`、`TASKCTL.cpu` 指针、`TASK.home/migratable`、8 个新原型）；`smp.c` 2,674 → **2,724 行**（`in_task` 字段、`smp_cpu_tss_sel`/`smp_cpu_set_task`/`smp_cpu_in_task`、LAPIC 定时器按 `in_task` 分流、`smp_ap_idle` 先 `task_cpu_take` 再派发）；`bootpack.c` 7,844 → 7,852（自测调用点）。内核 `SystemKernel.exe` 558,628B → **562,136B**（1098 sectors）。

## 64 位线代码量（2026-12-23 刷新至 Alpha 1.81，含空行与注释，逐文件 LF 计数）

| 文件 | 行数 |
|---|---|
| myos64\boot\head.asm | 256 |
| myos64\boot\mbr.asm | 167 |
| myos64\boot\trampoline.asm | 127 |
| myos64\build.ps1 | 144 |
| myos64\kernel\acpi.c | 512 |
| myos64\kernel\acpi.h | 69 |
| myos64\kernel\asm64.asm | 823 |
| myos64\kernel\asm64.h | 59 |
| myos64\kernel\cdrom.c | 434 |
| myos64\kernel\cdrom.h | 39 |
| myos64\kernel\console.c | 116 |
| myos64\kernel\console.h | 10 |
| myos64\kernel\cursor.c | 133 |
| myos64\kernel\cursor.h | 16 |
| myos64\kernel\fb.c | 451 |
| myos64\kernel\fb.h | 49 |
| myos64\kernel\gfx.c | 183 |
| myos64\kernel\gfx.h | 12 |
| myos64\kernel\idt.c | 159 |
| myos64\kernel\idt.h | 8 |
| myos64\kernel\ioapic.c | 203 |
| myos64\kernel\ioapic.h | 27 |
| myos64\kernel\irq.c | 106 |
| myos64\kernel\irq.h | 16 |
| myos64\kernel\iso.c | 435 |
| myos64\kernel\kmain.c | 660 |
| myos64\kernel\kstring.c | 106 |
| myos64\kernel\kstring.h | 13 |
| myos64\kernel\lapic.c | 203 |
| myos64\kernel\lapic.h | 38 |
| myos64\kernel\lineedit.c | 277 |
| myos64\kernel\lineedit.h | 16 |
| myos64\kernel\mm.c | 335 |
| myos64\kernel\mm.h | 20 |
| myos64\kernel\paging.c | 1,005 |
| myos64\kernel\paging.h | 111 |
| myos64\kernel\ps2.c | 525 |
| myos64\kernel\ps2.h | 72 |
| myos64\kernel\sched.c | 869 |
| myos64\kernel\sched.h | 139 |
| myos64\kernel\serial.c | 46 |
| myos64\kernel\serial.h | 10 |
| myos64\kernel\smp.c | 629 |
| myos64\kernel\smp.h | 128 |
| myos64\kernel\types.h | 16 |
| myos64\kernel\user.c | 502 |
| myos64\kernel\user.h | 66 |
| myos64\kernel\vga.c | 219 |
| myos64\kernel\vga.h | 17 |
| myos64\kernel\wm.c | 4,025 |
| myos64\kernel\wm.h | 108 |
| myos64\run64.bat | 31 |
| myos64\tools\cdtest.ps1 | 118 |
| myos64\tools\edittest.ps1 | 61 |
| myos64\tools\gen_codesize.py | 91 |
| myos64\tools\keytest.ps1 | 37 |
| myos64\tools\mouseprobe.ps1 | 26 |
| myos64\tools\mouseprobe2.ps1 | 25 |
| myos64\tools\pe2flat.py | 40 |
| myos64\tools\ppm2png.py | 39 |
| myos64\tools\shelltest.ps1 | 109 |
| myos64\tools\shot.ps1 | 29 |
| myos64\tools\shot64.py | 16 |
| myos64\tools\smoke64.ps1 | 50 |
| myos64\tools\uwintest.ps1 | 91 |
| myos64\tools\wmtest.ps1 | 140 |
| myos64\user\p0_hello.asm | 22 |
| myos64\user\p1_crash.asm | 16 |
| myos64\user\p2_spin.asm | 12 |
| myos64\user\p3_fpu_a.asm | 34 |
| myos64\user\p4_fpu_b.asm | 31 |
| myos64\user\p5_proc.asm | 39 |
| myos64\user\p6_child.asm | 16 |
| myos64\user\p7_demand.asm | 29 |
| myos64\user\p8_cow.asm | 56 |
| myos64\user\p9_uwin.asm | 325 |

**合计（不含 hankaku_data.h / trampoline_data.h / obj 下生成物）：16,192 行 / 76 文件**（逐目录可复核：`(root)` 2 文件 175 行、`boot` 3 文件 550 行、`kernel` 47 文件 14,015 行、`tools` 14 文件 872 行、`user` 10 文件 580 行）。

**逐轮增量**（1.79 相对 1.78，同一 LF 口径）：`wm.c` 1,661→**4,025**（+2,364，M4a 桌面壳层整章：桌面图标 / 任务栏 / RTC 时钟 / 开始菜单 / 记事本 / 文件管理器 / 键盘路由 / 壳层自检）；`wm.h` 39→**108**；`kmain.c` 566→**660**（版本串 1.79、M4 启动块、`wm_key` 路由、`WM_DUMP` 开关）；`ps2.c` 492→**525**（中断里排空输出缓冲，修丢键）；`console.c` 92→**116**（`kputs_u` + 持锁期间屏蔽 IF）；`asm64.asm` 800→**823**（`cpu_irq_save/restore`）；`tools` 新增 `shelltest.ps1` 109 行（M4 键鼠端到端脚本）；`smoke64.ps1` 把 `Shell PASS` 加进门槛。
**1.78 的 10,634 行 / 68 文件作废**：那是 `Measure-Object -Line` 的结果（不计空行），同口径重算为 13,606 行；1.81 按逐文件 LF 计数得 16,192 行 / 76 文件（1.79→1.80→1.81 依次 16,192 前的中间值见各增量小节）。

- 本轮（Alpha 1.77，64 位 M2 收尾）：新增 `kernel\lineedit.c` 245 + `lineedit.h` 14（行缓冲 + 8 条历史 + 光标移动 + Del/BS + Tab 对齐）；`ps2.c` 326→459（`0xE0` 扩展键表 `ext_code`、F1–F12 `fn_code`、`0xE1` 吞字节、mods 快照、IntelliMouse 握手 `mouse_enable_wheel`、4 字节包与滚轮 `m_dz`、按钮异或 `m_changed`）、`ps2.h` 30→63（KEY_* 与 MOD_* 常量、事件加 `code`/`mods`、`ps2_get_mouse` 增 `dz`/`btn_changed`）；`vga.c` 169→176 增 `vga_getpos()`、`vga.h` 14；`kmain.c` 468→475（输入泵改走行编辑、滚轮/点击语义）；`tools\edittest.ps1` 新增（扩展键 + 历史 + Del + 点击注入的自动验收脚本）。另修两个真 bug：Enter/BS/Tab 只给字符不填 `code` 导致“回车像死键”；行编辑器把 `vga_gotoxy(x,y)` 当 (行,列) 传导致画到第 0 行。
- 本轮（Alpha 1.76，64 位 M2 输入层 + IOAPIC 派发）：新增 `kernel\ioapic.c` 177 + `ioapic.h` 21、`ps2.c` 326 + `ps2.h` 30、`irq.c` 91 + `irq.h` 12；`cursor.c` 重写为"只写 LFB + 从后缓冲擦除"118 行 + `cursor.h` 14；`acpi.c` 456（MADT type 2 中断源覆盖表、`acpi_irq_gsi/acpi_irq_flags`）、`acpi.h` 60、`idt.c` 148（`0x20..0x2F` 前置分流到 `irq_dispatch`）、`vga.c` 169（`fb_putc` 单格 `fb_present_rect` + 指针 hide/redraw）、`fb.c` 403（新增 `fb_lfb_pixel`）、`kmain.c` 468（PS/2+IRQ+cursor 初始化块、`input_thread`、`fb_bb_begin`）。另修一处调度饥饿：输入泵 `PRIO_HIGH` 忙等剥夺同核 NORMAL 任务，改 `PRIO_NORMAL` 后 `Proc` 回到 PASS。
- 本轮（Alpha 1.73，64 位 M0 per-core 地址空间 + 三把锁）：`paging.c` 990→1005（`g_as_cur[256]` 取代全局量、`as_cpu_slot()`、`as_switch` 引用计数、`as_destroy` 改释放语义、`pg_init` 填 256 槽）、`paging.h` 110→111（`struct addrspace` 加 `refs`）、`sched.c` 780→806（`rq_lock[MAXCPU]` + `*_locked` 内部版、`sched_start_task`、`user_cpu_ticks[]`/`sched_user_cpu_count()`、create 不再入队）、`sched.h` 135→136、`user.c` 423→440（`SCHED_ANY_CPU` 投放 + start、`placed cpu` 行、`usercpus=` 判据）、`kmain.c` 404→411（三处 create 后补 start、spin/preempt 探针抬到 NORMAL）、`mm.c` 232→257（`mm_lock` IRQ 安全锁包四个分配入口）、`asm64.asm` 778→808（`spin_irqsave`/`spin_irqrestore`）、`smp.h` 118→124。实测 `-smp 2/4/8/16/96` 全 PASS（`Preempt` 探针在 4/8/16/96 均 PASS，`usercpus=2~5`，`frames=16898` 与 1.72 一致），4 核 150s、8 核 120s 长跑零异常。
- 本轮（Alpha 1.72，64 位多核上限）：`acpi.h` `MAX_CPU` 32→256、新增 `acpi_cpu_skipped()`；`acpi.c` MADT 两个处理器分支由"满即丢弃"改为 `cpu_skipped++` 计数；`smp.c` 启动行补 `skipped=`。实测 `-smp 4/16/48/64/96`：全核上线、`Timer : PASS (96/96 cores ticked)`、`Proc : PASS`、零异常；96 核冷启动到 PASS 用 6.1 秒。

## Alpha 1.78 增量（32 位多核任意核数 + 光驱）

| 项 | 1.77 | 1.78 | 变化 |
|---|---:|---:|---|
| `SystemKernel.exe` | 566,708 B / 1,107 sectors | 583,944 B / 1,141 sectors | +17,236 B（上限从 1,140 放宽到 1,148） |
| haribote 源码 | 88 文件 / 51,855 行 | 91 文件 / 53,164 行 | +3 文件 / +1,309 行 |
| 其中 `.c` | 78 / 48,649 | 81 / 49,932 | 新增 `atapi.c` 393、`iso.c` 400、`cdrom.c` 332 |
| 其中 `.h` | 4 / 1,972 | 4 / 1,998 | `bootpack.h` +26（`ISOENT` 结构、`atapi_*`/`iso_*`/`ui_open_cdrom` 原型、`TASK_MAX_CPU`、`task_max_cpu`） |
| 其中 `.nas` | 6 / 1,234 | 6 / 1,234 | 未变 |
| 工具脚本 | 59 / 4,261 | 59 / 4,300 | `mkiso.py` 补 `readme_text()`/`build_rootdir()`、修目录记录字段 |

- 改动的既有文件（按行数变化）：`smp.c` 2,744→2,834（每核表动态化：`smp_zalloc`/`smp_alloc_cpu`/`smp_max_cpu`/临时表回落）、`console.c` 2,844→2,940（`cdrom`/`cdinfo`/`isols`/`isocat` 四条命令）。
- 镜像构成的注意点：`cdrom.c` 的目录数组（32×76B）与 2KB 预览缓冲**必须**走 `memman_alloc_4k` 运行时分配；若写成静态数组，镜像会多出约 10KB（≈20 扇区），直接超掉 1,148 扇区的守卫。

## Alpha 1.79 增量（32 位线：光驱验收闭环）

| 项 | 1.78 | 1.79 | 变化 |
|---|---|---|---|
| `SystemKernel.exe` | 583,944 B / 1141 sectors | **564,476 B / ≈1103 sectors** | 清调试串 + 关掉逐次打印分支，扇区余量从 7 回到 ≈45 |
| 内核源码 | 91 文件 / 53,164 行（旧口径） | **92 文件 / 54,282 行**（LF 口径） | 口径重算 + 本轮删调试串，净行为负 |
| 其中 `.c` | 81 / 49,932 | **82 / 51,033** | `menu.c` 计入；`atapi.c` / `iso.c` 本轮加 sense 重试与 load 回退 |
| 其中 `.h` | 4 / 1,998 | **4 / 2,015** | `bootpack.h` 去掉 `dwm_dbg_layer` 声明、留 `atapi_load` |
| 其中 `.nas` | 6 / 1,234 | **6 / 1,234** | 未变 |
| 合成器 `dwm` | 1 / 1,192 | **1 / 1,192** | 未变（本轮只动内核侧 `haribote/dwm.c`） |
| 工具脚本 | 59 / 4,300 | **60 / 4,459** | `mkiso.py` 改放真 PE32 `hello.exe`、条目名 `HELLO.EXE`；`smoke.ps1` 加 `h:<HMP>` 令牌（外部 eject/change 换盘测试） |

- 本轮逐文件（LF 行数）：`atapi.c` 533（`at_sense` 重写 + `atapi_load` 用 LoEj 关盘 + TUR 三连重试 + IDENTIFY 数据校验）、`iso.c` 620（`iso_sync` 空盘时一次 load 回退）、`ui.c` 2,827、`console.c` 2,988（`cdeject` / `cdload`）、`bootpack.c` 7,859（`task_cons_res_free` 幂等释放、`close_guiwin` 0x800 守卫、appmode 1→0）、`bootpack.h` 1,474、`dwm.c` 1,166（内核侧合成器 API）、`cdrom.c` 385、`menu.c` 151。
- 口径：本轮起 32 位两表也改为**逐文件 LF 计数**（含空行与注释），与 64 位一致；旧的 `Measure-Object -Line` 数（53,164 / 4,300 等）只作对照，不再作为基线。

## Alpha 1.79 增量（64 位 M4a 桌面壳层）

| 项 | 1.78 | 1.79 | 变化 |
|---|---|---|---|
| `myos64.img` | 1,049,088 B | 1,049,088 B | 未变（`kernel.bin` 393,216 B，入口 VA 0x268b0→**0x26930**） |
| 镜像 SHA256 | `A6DE5725…41CFC` | `D3E475EE…06112` | 内容变化见下 |
| `wm.c` | 1,472 行（旧口径） | **3,202 行**（LF 口径） | M4a 整章约 +1.5 千行 |
| `wm.h` | 37 | 56 | 导出 `wm_key`/壳层自检/探针 |
| `kmain.c` | 520 | 604 | 版本串 1.79、M4 启动块、`wm_key` 接入、`WM_DUMP` 开关 |
| `ps2.c` | 467 | 525 | 键盘中断排空输出缓冲（修快速输入丢键） |
| `console.c` | 92 | 116 | `kputs_u` + 临界区 `cli`（修多核日志叠行） |
| `asm64.asm` | 750 | 823 | `cpu_irq_save/restore` |
| 工具脚本 | 6 个 | 8 个 | 新增 `shelltest.ps1`（M4 端到端）、`gen_codesize.py`（本表生成），`smoke64.ps1` 加 `Shell PASS` 门槛 |

- M4a 的功能面：桌面 4 图标（矢量绘制，单击选中/再击打开）、任务栏（Start + 窗口按钮 + RTC 双行时钟）、开始菜单 7 项、记事本（行缓冲 + 方向/Home/End/Tab/BS/Del + 标题光标读数）、文件管理器（只读内置卷 `APPS/README.TXT/SYSTEM.INI/HELLO.TXT`，`.TXT` 回车送进记事本）、键盘路由到应用（`wm_key` 先于行编辑）。
- 未走静态大表：记事本 512×200 行索引块（≈100KB）走 `kmalloc` 首次打开时分配，静态化会直接顶爆镜像容量上限——与 1.78 `cdrom.c` 同一条经验。

## Alpha 1.80 增量（64 位 M4b 用户态窗口）

| 项 | 1.79 | 1.80 | 变化 |
|---|---|---|---|
| `myos64.img` | 1,049,088 B | 1,049,088 B | 未变（定长镜像） |
| `SystemKernel.exe`（原 `kernel.bin`） | 393,216 B | **401,408 B** | +8,192 B（入口 VA 0x26930 不变） |
| 镜像 SHA256 | `D3E475EE…06112` | `2D93F73C…36F9E4` | 内容变化见下 |
| 64 位源码 | 70 文件 / 13,728 行 | **72 文件 / 14,846 行** | +2 文件 / +1,118 行（含 1.80 补记的 build.ps1 +4） |
| 其中 `kernel` | 44 / 12,089 | **44 / 12,787** | +698（`wm.c` 3,736、`user.c` 502、`sched.c` 869、`kmain.c` 629、`wm.h` 108、`user.h` 66） |
| 其中 `user` | 9 / 255 | **10 / 580** | 新增 `p9_uwin.asm` 325 行（第一条 ring-3 GUI 程序） |
| 其中 `tools` | 12 / 663 | **13 / 754** | 新增 `uwintest.ps1` 91 行（5 步用户窗口端到端） |

- M4b 的功能面：`SYS_WM_OPEN/BLIT/POLL/CLOSE/INFO` + `SYS_ALLOC` 六个 syscall；内核保留 chrome 并把所有像素拷贝留在内核（blit 前 `pg_user_range` 校验 + `kmemcpy`）；ring-3 用自己的缓冲画 body、用事件环收 `MDOWN/KEY/CLOSE/FOCUS`；任务退出/崩溃由 `user_on_task_exit → wm_uw_owner_exited` 收窗；文件管理器 `APPS` 目录新增 `PAINT.EXE`，回车走 `user_launch(9)`。
- 依然不写静态大表：p9 的 378×273×4 = 412,776 B 像素缓冲走 `SYS_ALLOC`（内核侧 `as_va_alloc` + 逐页 `as_map_alloc`），塞进 flat 镜像会直接超 32KB/程序的装配上限。

### 1.80 补记：硬限制 ⑦⑧ 登记 + 内核产物改名（同日）

| 项 | 改前 | 改后 | 说明 |
|---|---|---|---|
| 64 位内核产物名 | `obj\kernel.bin` | **`obj\SystemKernel.exe`** + `obj\SystemKernel.flat` | 按硬限制 ⑦ 统一名；`.flat` 只是 MBR 按 LBA 加载的扁平副本，不是第二个名字 |
| `build.ps1` | 152 行 | **156 行** | 链接输出/map/扁平三者改名 + 注释（64 位线合计 14,842 → **14,846**） |
| `tools\mkdisk.py` | 391 行 | **394 行** | `DIR_FILES` 里 `NOTE.EXE` → **`NOTEPAD.EXE`**（合法 8.3，无需 `~1` 截断），记事本对外名与 Windows 一致 |
| 32 位 `myos.img` | — | 201,326,592 B / SHA256 `F01E3C5A…` | 只换目录项，内核 `SystemKernel.exe` 570,988B 未重编；`smoke.ps1` 启动到 DWM 合成器上线、光盘挂载 `MYOS_2026`、无 `EXC` |
| 工具脚本合计 | 4,459 行 | **4,462 行** | 含上面 `mkdisk.py` +3 |

> 本轮没有新增 C 代码：⑦⑧ 是登记 + 第一刀改名，64 位只动构建脚本，32 位只动镜像装配脚本。三条「从内核拆成独立进程」的活（`taskmgr.exe` / `explorer.exe` / 记事本进程化）计入后续轮次。

## Alpha 1.81 增量（64 位 D1 光驱：ATAPI + ISO9660/Joliet）

| 项 | 1.80 | 1.81 | 变化 |
|---|---|---|---|
| `myos64.img` | 1,049,088 B | 1,049,088 B | 未变（定长镜像 = MBR 512B + 2048×512） |
| `SystemKernel.exe` | 401,408 B | **430,080 B** | +28,672 B（入口 VA 0x26930 → **0x28cf0**） |
| 镜像 SHA256 | `2D93F73C…36F9E4` | `DE0446D1…23279` | 内容变化见下 |
| 64 位源码 | 72 文件 / 14,846 行 | **76 文件 / 16,192 行** | +4 文件 / +1,346 行 |
| 其中 `kernel` | 44 / 12,787 | **47 / 14,015** | +3 文件 / +1,228 行：新增 `cdrom.c` 434 + `cdrom.h` 39 + `iso.c` 435；`wm.c` 3,736 → **4,025**（CD 浏览 + 访问层 + 标题同步）；`kmain.c` 629 → **660** |
| 其中 `tools` | 13 / 754 | **14 / 872** | 新增 `cdtest.ps1` 118 行（D1 四步键鼠端到端 + 串口断言） |

- D1 的功能面：`cdrom.c` 走 PIO 轮询跑完整 ATAPI PACKET 命令族（`IDENTIFY PACKET DEVICE` 判据、`TEST UNIT READY`、`READ CAPACITY(10)`、`READ(10)` 单块、`REQUEST SENSE`、`PREVENT ALLOW MEDIUM REMOVAL`、`START STOP UNIT`），并维护介质代次供换盘失效；`iso.c` 解 ISO9660 PVD + Joliet SVD，提供 `iso_list/iso_read/iso_resolve/iso_sync/iso_boot_dump`；`wm.c` 文件管理器 `C:\` 根新增 `CD:` 条目，进去即 `E:\` 真实光盘目录，新增 `fs_n/fs_name/fs_isdir/fs_bytes/fs_title` 访问层让内核卷与光盘共用同一套渲染，`files_sync_title()` 让标题与任务栏跟路径走。
- 不写静态大表照旧：`cdrom.c` 的目录缓冲与 `iso.c` 的两份 2048B scratch 之外的临时空间都控制在静态段内，`iso_list` 每层重挂时复用同一块 24 项目录数组（`wm.c` 的 `cd_ent[24]`），没有为光盘再开一条大数组——沿用 1.78 记的那条经验（静态大表会顶爆镜像上限）。
- 32 位本轮无改动，三张表数字不动。


