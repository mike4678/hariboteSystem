# MyOS 工程交接清单（当前基线 Alpha 1.31）

> 源码：`E:\OSDev\myos\haribote`；工具链：`E:\OSDev\z_tools`（必须在源码上一级）。
> 版本号一律 `Alpha x.x`；编译中间产物（`.lst/.obj/.map/.bim/.hrb/.gas`）交付前清理，保留 `.nas/.sys/.bin`。
> 本清单已把 1.24→1.30 的重复小节与 SMB 排查流水账合并为下面的三档状态表；帧级历史记录见旧版本。

## 一、环境与命令

- 编译：`cd E:\OSDev\myos\haribote` 后 `..\..\z_tools\make.exe -r`（clean：`make -r clean`）
- **发布目录（所有产物落点）**：`C:\Users\Administrator\Doubao\chats\2026-12-19\new-chat-1`（下文记为 `REL`）。`myos.img`、`myos.vhd`、`myos-install.iso` 全部生成到 `REL` 下，不再留在工程根；`REL\run.bat` 用相对路径 `-hda myos.img`，镜像落同目录即可直接启动。
- **生成前清理（强制）**：每次打包前先清空 `REL` 下除 `run.bat` 以外的全部内容（旧镜像、旧快照子目录、其他文件一律删除）。PowerShell 命令：
  ```powershell
  $REL="C:\Users\Administrator\Doubao\chats\2026-12-19\new-chat-1"
  Get-ChildItem $REL -Force | Where-Object { $_.Name -ne "run.bat" } | Remove-Item -Recurse -Force
  ```
  - 若旧目录被进程占用（报错 `used by another process`），先关闭浏览/挂载该目录的资源管理器窗口或虚拟机，再重跑上面的清理命令；占用未释放前不要强杀桌面进程。
- 打包硬盘/VHD：`cd E:\OSDev\myos` 后 `python tools\mkdisk.py --vhd --outdir $REL`（`--outdir` 缺省时落到工程根，保持兼容）。
- 打包安装盘：`python tools\mkiso.py --disk $REL\myos.img --out $REL\myos-install.iso`。
- **交付惯例：每次重大更新（内核/驱动/界面/打包链路改动）后，必须按 `make → 清理 REL → mkdisk --vhd --outdir REL → mkiso` 顺序重新生成一次 `img/vhd/iso`**，不得只更新硬盘镜像而留旧安装盘。
- QEMU：`D:\Program Files\qemu\qemu-system-i386.exe`；`run.bat` 用 `-hda myos.img -m 128 -vga std -netdev user -device rtl8139`
- 交付前核验：`g_demo=0`（`bootpack.c`，0=真实登录态，禁止改成 demo）；`haribote.sys` 时间戳必须早于镜像时间戳，镜像早于 ISO。
- 凭据：SMB `192.168.2.50:445`，用户 `Home`，密码 `123456789@q.com-`，共享 `music`；SSH `192.168.2.253:22`，用户 `test`，密码 `admin@123`（22 端口关闭、无 SSH 日志）。

## 二、当前构建基线（2026-12-20）

- 内核产物已由 `haribote.sys` 改名为 `SystemKernel.exe`（427572 字节）；`myos.img`/`myos.vhd` 192.0 MB；`myos-install.iso` 192.1 MB（含最新内核与子目录，产物统一落在发布目录 `REL`）。
- `g_demo = 0`，真实登录态（Administrator 默认空密码，回车即进）。
- 打包脚本已支持多级目录写入：`SYSTEM\` 放示例程序/库，`USERFOLDER\ADMIN\DESKTOP\` 放桌面示例程序（含记事本 `NOTE.HRB`）；父目录子目录条目已登记，可被内核下钻枚举。
- 本轮编译链路曾误清 `.nas` 源，已从备份恢复 `mbr/ipl32/asmhead/naskfunc/alloca.nas`；clean 后可按通用规则自动重编。

## 三、状态总表

> 状态：✅ 已完成（代码落地、干净编译通过、镜像已打包）｜ 🟡 部分落地 / 待实机验证 ｜ ⬜ 未开始（前置/阻塞未满足）。
> 编号沿用用户原始提报顺序。

### A. 已完成 ✅

| 编号 | 需求 | 落地位置 / 备注 |
|---|---|---|
| 20 | 启动后默认不打开控制台 | 已落地。 |
| 22 | 任务栏可放顶部/左侧/右侧/底部 | `TBPOS` 符号在位；偶发丢失问题见 🟡 #23。 |
| 4 | 网络加密原语 MD4/MD5/HMAC-MD5、NTLM/NTv2 | `crypt.c`/`ntlm.c`，自测全过，对照 impacket 基准哈希一致。 |
| 12 / 5 | SMB 协商、NTLMv2 登录、TreeConnect、列目录、Read/Write/Close/Logoff 闭环 | 真机端到端打通；读回校验通过；协商降级 2.1/2.0.2 避开会话级强制 AES-CCM。 |
| 12 / 5 | 大文件分块上传 | `smbputf HOST SHARE RFILE LFILE`，1KB 分块循环写，写完 close+logoff；16500B 文件 MD5 与本地一致。 |
| 28 | 开始菜单"运行"对话框 | `run_task`/`ui_open_run`：`cmd/console` 开控制台、`calc` 计算器、`systemver/about` 关于页；其余程序/`.exe`/`.hrb`/`smb ...` 命令透传新控制台。 |
| 29 | 开始菜单"我的文档"入口 | `ui_open_mydocs`，文件管理器定位用户文档目录，找不到退回根目录。 |
| 6 | 文件复制 / 粘贴 | `ui.c` 剪贴板（源目录簇 + 文件名）；复制入剪贴板，粘贴落盘，同名不覆盖；目录暂不复制。 |
| 41 | 文件类型识别 + 图标 + 后缀约定文档 | `.exe/.hrb/.sys/.dll/.jpg/.png/.bmp/.wav/.txt/目录` 类型图标在位；约定文档 `docs/文件后缀与类型约定.md`。 |
| 45 | `help` 列出全部支持命令；`.exe` 直接运行 | `help` 补全 svc/gp/sch/drvlist/drives/dump/img/wall/langmode/tz 等；`.exe`→PE32 加载，其余→`.hrb`。 |
| 35 | 外部程序 SDK / 对接规范文档 | `docs/SDK-外部程序对接规范.md`，API 表已到 30 号，含目录构建链路、最小程序结构与已知限制。 |
| 40 | 目录规整地基：路径解析层 + 启动骨架 + 控制台目录命令 + 桌面图标目录化 + 打包子目录写入 | `file.c` `f32_resolve/f32_mkdir_path/f32_create_path`；启动建 `SYSTEM`、`USERFOLDER\ADMIN\DESKTOP`；控制台 `dir/cd/mkdir`；桌面扫描 DESKTOP 枚举外部图标；`mkdisk.py` 子目录写入已落地。 |
| 41 / 42 | LFN 长文件名支持（读/写/删/判重） | 长名成组拼回、大小写不敏感匹配、自动生成 8.3 短名（`~N` 冲突递增）、删除连带清 LFN 组；`FAT32ENT.name` 扩到 64 字节。 |
| 11 | 驱动模块登记 / 加载框架骨架 | `drvreg.c`：PCI ID、名、类别、绑定状态、probe 钩子；启动扫描枚举绑定；`drvreg_load_sys` 解析 `.sys` 映像头登记空槽；控制台 `drvlist` 展示类别。 |
| 36 | 鼠标状态读取 API（前置） | 内核全局 `g_mouse_x/y/btn`；系统调用 28=X、29=Y、30=按键位掩码；apilib `api_mouse_x/y/btn`，`apilib.lib` 已重打，SDK 表补 28–30。 |
| 24 / 38 / 39 | 关于页独立文件 + 版权 + 授权许可本地占位 | `about.c` Windows 关于布局；版权原文"此系统版权由豆包、30天自制操作系统作者、Source 版权所有"；授权页硬件唯一码（注册码）、许可码输入框、状态（已注册/注册失败/未注册），本地比对占位，联网校验依赖 TLS。 |
| 21 | 开机菜单框架：倒计时、内存测试、F8 五项标志、启动日志落盘 | `reg BootTimeout`、`memtest_diag`、F8 五项标志在位；选"记录启动日志"后落盘 `LOG.TXT`。 |
| 25 | 蓝屏 / panic / 转储标志挂钩 | `kernel_panic`、`DUMPEN`、`g_no_restart`、崩溃重启/日志标志已挂钩。 |
| — | 链接 `__alloca` 修复 | `alloca.nas` 复制进内核目录并加入 `OBJS_BOOTPACK`，clean 后自动重编。 |
| 42 | 内核文件名改 `SystemKernel.exe`（打包/加载链路同步） | `Makefile` 产物改名 `SystemKernel.exe`；`mkdisk.py` 读该内核、根目录项用 8.3 短名 `SYSTEMK~1.EXE`；引导按固定 LBA/簇加载、不按名查找，C 源码内无 sys 文件名硬引用（已核实）。内核编译通过、镜像已重打。遗留：磁盘长名 LFN 目录项组尚未写入打包脚本（当前 8.3 短名）；`file.c` 读 LFN 已支持。 |

### B. 部分落地 / 待实机验证 🟡

| 编号 | 需求 | 现状 | 待办 / 阻塞 |
|---|---|---|---|
| 23 / 26 | 任务栏偶发丢失、进桌面花屏不稳定 | 置顶防丢失、任务栏固定、`sheet_updown` 坐标钳位等代码已落。 | 需真机截图复核；花屏竞争未在自动化环境复现。 |
| 25 | 内存耗尽蓝屏 + 小内存转储 | panic/转储/重启标志已挂钩。 | 128MB QEMU 未压出 OOM；蓝屏画面与 `CRASH.DMP` 未实机目视确认；标志置位后的行为路径待消费。 |
| 21 | 开机菜单：倒计时可改、内存测试、F8 五项落库生效 | 框架/符号在位。 | 待真机目视复核；倒计时时长在"启动与故障恢复"可改、五项引导标志位落库与生效需复核。 |
| 24 | 关于页对齐 Windows 关于样式 | 独立文件 + 布局 + 版权 + 授权在位。 | 界面样式对齐程度待真机目视。 |
| 40 | 目录规整：多盘/盘符重定位、位置可调、快捷方式格式 | 解析层、固定骨架、控制台命令、我的文档定位、桌面枚举、打包写入已落。 | 多盘挂载/盘符重定位未接；用户文档与桌面位置调整到其他盘/目录未做；快捷方式参数/别名记录格式未做。 |
| 41 | 后缀命名约定规整（`.exe/.dll/.sys/.jpg/.png/.bmp` 统一改名） | 类型识别 + 图标 + 约定文档在位。 | 落盘统一改名需配合打包链路；`.dll/.sys` 运行时装载未实现。 |
| 47 | 窗口内容超限时右侧滚动条，可上下滑动 | 文件管理器已落地通用垂直滚动条：内容多于可视高度时右侧画轨道 + 按比例滑块；轨道上半点击向上翻页、下半点击向下翻页；方向键（上/下、n/p）跟随滚动，选中项自动纳入可视区。`ui.c` `fm_scrollbar` + 滚动条点击命中。 | **拖拽滑块**尚未做：依赖鼠标移动事件投递到外部/窗口任务的通道（同 #36 限制）；当前仅点击轨道翻页 + 键盘滚动。其他多行窗口（文本查看器等）尚未接入同一滚动条。 |
| 48 | 记事本程序 | 外部程序 `note/note.hrb`（桌面 `NOTE.HRB`）：命令行带文件名打开；可录入可打印字符、退格、回车换行、方向键上下左右移动光标；缓冲 4096。`apilib` 已加 31 号 `api_fwrite`（find→delete→create_path 覆盖写）。 | **保存闭环未做**：功能键 / Ctrl+S 不投递到外部程序，鼠标点击/移动事件通道未通（同 #36）；当前编辑不落盘。待补：保存按钮鼠标命中或快捷键通道；关闭时写回文件。 |
| 36 | 扫雷 / 纸牌 | 鼠标状态读取 API 就位。 | 点击/拖拽事件到外部程序的投递通道未做；点击/拖拽类游戏仍受限；`calc.hrb` 表达式计算器已在。 |
| 27 | 开始菜单多级；关机灰底三选项（关机/重启/注销） | 现有注销/关机项保留。 | 菜单仅点击事件、无 hover，多级展开状态机未做；关机/重启触发环境禁止实机执行，三选项动作未落地。 |
| 9 / 30 | 驱动器栏点击切盘符；"我的电脑"左侧盘符点击有效 | 左侧驱动器栏点击已接 `part_mount(i)` → `f32_remount` 重挂 FAT32 分区并刷新目录。 | 多分区/多盘场景点击切换效果待真机目视复核；盘符重定位到其他盘/目录未做。 |
| 18 | 兼容所有机器（不只虚拟机） | 未承诺、未验证。 | 需真机跨机器兼容性测试。 |

### C. 未开始 ⬜（前置/阻塞未满足）

| 编号 | 需求 | 缺什么前置 / 阻塞原因 |
|---|---|---|
| 31 | HTTPS / TLS 支持 | 缺 TLS 密码学与握手；现有加密原语仅 MD4/MD5/HMAC-MD5。 |
| 13 | SSH 完整通道：X25519 密钥交换 + chacha20 对称加密 | 仅明文横幅/端口探测；无独立 ssh 文件；chacha/x25519 符号为 0；测试服务器 22 端口关闭。 |
| 34 | 硬件信息生成唯一识别码 + 联网到 `system.csource.com.cn` 注册并接收补丁 | 本地机器码派生已有；联网注册依赖 TLS 闭环 + 服务端。 |
| 14 | USB HID / U 盘：枚举 + HID 报告 + Bulk-only RBC 大容量存储 | 仅 UHCI 控制器探测；无控制传输/描述符/HID/大容量存储。 |
| 15 | 64 位图形层 | 现状仅 `sys.c` `cpu_longmode()` 用 CPUID(0x80000001) EDX bit29 探测 CPU 是否支持长模式，**未进长模式**，无 64 位内核、无 64 位图形接通。落地前置：分页表（PML4/PDPT/PD/PT）、长模式 GDT、64 位入口与栈、64 位 IDT/中断异常重写、64 位工具链；现有 32 位 C/汇编需重编译/重写；当前 32 位未分页、MMU/MMIO 与中断驱动栈不成熟。属长期 Backlog，不盲目开工。 |
| 49 | 启动 Logo 阶段看不到画面（引导/Logo 无显示，进桌面后正常） | 现象：从引导/Logo 起画面不可见；进入桌面后不再花屏、显示正常。先登记待修，优先度排在大项之后。排查方向：引导段 VBE 模式与 32bpp 色深矛盾（见 4.2）、Logo 绘制发生在帧缓冲切换之前、早期后端接管时序。 |
| 11 | 真实厂商驱动（用户明确要求必须实现，不限手段） | 框架与登记/绑定就位；缺真实 `.sys` 映像、probe 硬件初始化与寄存器驱动。 |
| 4 | Aero 背景模糊 + 窗口缩放/淡入动画 | 仅标题栏渐变 + 圆角；`aero/blur/fade/rounded` 符号为 0。 |
| 37 | 进程/模块隔离：GDI 进程、desktop 进程、print 进程独立，模块崩溃不拖垮系统，崩到内核则蓝屏保护 | 窗口/程序内嵌内核，未拆独立进程模型。 |
| 44 | 控制台改为独立程序 `cmd.exe`，放 `c:\system\`；启动仅显示两行：`Source System [版本 xxxx]` + 提示符 `C:\system>` | 独立程序/进程模型未拆；当前仅简化了 banner 界面。 |
| 46 | "关于"做成独立程序 `SystemVersion.exe`，三入口（运行输 `systemver`、开始菜单"关于"、窗口帮助菜单"关于"）都指向它 | 进程/独立程序模型未拆；`systemver` 运行入口已接通关于页。 |
| 43 | SMB 访问多通道：运行框、地址栏 `\\ip`、独立 SMB 程序；不能只在控制台访问 | 文件管理器数据模型基于本地 FAT32 簇，未接 SMB 列举；运行框透传 `smb ...` 命令通道已通。 |
| 33 | 合规约束：实现上规避与微软实现方式一致，不得照搬微软实现 | 贯穿全工程的设计约束，非可独立交付的代码模块。 |
| 32 | 修复 VMware 中花屏问题 | 🟡 部分落地：SVGA II 探测握手/32bpp 模式/FIFO 刷新骨架已入 `video.c`；本轮按 OSDev 规范修正端口基址=`BAR0-1`（旧版误清 bit1 导致端口错位、寄存器读回异常）、FB/FIFO 地址优先寄存器回退 BAR、绘制层帧缓冲切到后端 FB、FIFO 尺寸异常兜底。QEMU `-vga std` 回归正常（识别 Bochs-BGA `1234:1111`）。**待 VMware 实机复测**：核对后端识别行、FB/FIFO 地址、32bpp 画面是否出帧；自动化环境绑不到 VMware 窗口，无法自行实机验证。 |

## 四、#32 VMware 花屏：根因结论、已采集环境与修复前置

### 4.1 已采集环境（用户提供）

- VMware Workstation 17.0.2 build-21581411；客户机类型 win95；CPU 1 核 1 线程，内存 64M，显存 16MB（`graphicsMemoryKB=16384`）；网卡 NAT，软盘禁用，光驱挂 install.iso；共享宿主机磁盘/剪贴板。
- 现象：从引导界面起就不正常，只能看到局部画面 + 偏色，必现。
- 对照：同一份 `myos.img` 在 QEMU（`-vga std`）下正常；最早安装包版本在 VMware 正常，不知哪个版本开始回归。

### 4.2 根因（代码证据链）

1. 内核绘制层全程按 **32bpp**：`graphic.c` boxfill8/putfont8、`sheet.c` 离屏合成与 LFB 输出按 `unsigned int*`、行距 `*4`、桌面缓冲按 `w*h*4` 分配。
2. 引导段 `asmhead.nas` 请求 VBE 模式 `0x105`（1024×768×**8bit**），BPP 校验 ==8；内核 `vbe_setmode` 再用 Bochs VBE 端口 `0x01ce/0x01cf` 写 32bpp（寄存器 3 = BitsPerPixel = 32）。
3. QEMU `-vga std` 模拟 Bochs BGA（PCI `0x1234:0x1111`），`0x01ce` 端口生效，切到 32bpp，与绘制对齐 → 正常。
4. VMware SVGA II（PCI `0x15ad:0x0405` / 旧 `0x0710`）**不模拟 Bochs VBE 端口**；端口写被忽略，且内核也没有 SVGA II 驱动去配置 SVGA 帧缓冲。模式停留在 BIOS 默认/8bit 布局，32bpp 帧缓冲写入每像素占 4 字节、行距与颜色通道错位 → 局部可见 + 偏色，必现。
5. 回归推断：早期绘制为 8bit 与 `0x105` 一致；重构把图层/绘制改成 32bpp 并加 Bochs 端口切换，QEMU 能切过去，VMware 切不过去即回归。

### 4.3 本轮已落地（低风险，QEMU 回归通过）

- `pnp.c` 设备表补 VMware SVGA II（`0x15ad:0x0405`、`0x0710`），枚举/lspci 可识别。
- 串口初始化 `serial_init()` 提前到 `video_init` 之前（原 `ser_init` 在 net daemon 内，UART 未初始化导致启动早期 VIDEO 诊断字节被丢弃、日志里缺后端行）；通道同 `net.c` `ndbg`，落 serial 文件 `debug.log`。
- 修正 `vbe_setmode` 注释笔误（32bpp 非 8bpp）。
- 已 clean 全量重编、重打 img/vhd；`g_demo=0`，产物时间戳 sys 早于镜像。

### 4.4 彻底修复前置：VMware SVGA II 驱动（待实机环境配合验证）

内核未分页（GDT 全段 RW32，线性=物理），MMIO 帧缓冲可直接解引用；PCI 配置读、端口 I/O、memman 已在位。最小 2D 驱动骨架步骤：

> **本轮进展**：`video.c` 已落地 `svga_probe`（PCI 找 `0x15ad:0x0405/0x0710` → command 置 0x7 → BAR0 解析 I/O 基址 → 握手 0x90000002 → 读 FB/FIFO/CAPS 寄存器 → 初始化 FIFO）、`svga_set_mode`（写宽/高/BPP=32、ENABLE、登记 FB 地址与行距）、`svga_flush`（FIFO 提交 UPDATE + SYNC）。握手失败回退 VBE，不破坏 QEMU。
> **已修正**：BAR 空间判断写反——PCI BAR bit0=1 为 I/O 端口空间、bit0=0 为 MMIO（原代码把 I/O BAR 拒掉，导致 VMware 握手直接失败回退 VBE）。探测/握手失败时串口打出 `bar0/port/握手 id/bar1/bar2` 现场。
> **已修正**：FB/FIFO 物理基址取 BAR1/BAR2（清低 4 位标识位），不再用寄存器 `FB_START/FIFO_START` 的读回值（该版本设备上读回不可靠，曾把帧缓冲地址算成 `0x90000022`）。vmware.log 确证 FB=0xe8000000、FIFO=0xfe000000。**待 VMware 实机复测**：核对 `VIDEO backend=VMware-SVGA-II` 行与 FB/FIFO 地址；确认绘制层帧缓冲是否需从 `binfo->vram` 切到 SVGA FB（当前两者在 VMware 下同为 0xe8000000）。
> **本轮再修正（2026-12-20 9:46）**：端口基址按 OSDev 规范改为 `BAR0 - 1`（旧版 `(BAR0&~3)-1` 误清 bit1，端口偏 1，导致索引/数据端口错位、`FB_START/CAPS/FIFO_SIZE` 读回等于握手 ID 值）；FB/FIFO 地址优先用寄存器值，读回异常（0 或握手 ID）再回退 BAR1/BAR2；`video_init` 成功后把后端 FB 写回 `binfo->vram`，`shtctl_init` 随之用后端帧缓冲；`FIFO_SIZE` 异常兜底 8MB。QEMU `-vga std` 回归：后端识别 Bochs-BGA `1234:1111`、内核未崩。VMware 实机出帧仍待复测。

1. PCI 枚举找 `0x15ad:0x0405/0x0710`；command 寄存器置 `0x7`（内存/IO/bus master）。
2. 取 BAR：BAR0=I/O 端口（`base=(BAR0&~3)-1`）、BAR1=FB MMIO、BAR2=FIFO MMIO；按 BAR 低 4 位判 I/O/MMIO。
3. 握手：`REG_ID(0)` 写 `0x90000002` 读回校验；读 `FB_START(13)/FB_OFFSET(14)/VRAM_SIZE(15)/FB_SIZE(16)/CAPS(17)/FIFO_START(18)/FIFO_SIZE(19)/BPP(7)/宽(2)/高(3)`。
4. 模式：写宽/高/BPP=32/FB_START，`REG_ENABLE(1)=1`；初始化 FIFO（MIN/MAX/NEXT_CMD/STOP、`CONFIG_DONE=1`）。
5. 帧缓冲写 BAR1 MMIO；脏矩形刷新可发 `SVGA_CMD_UPDATE(1)` + `SYNC(21)`（FB 直写非必需）。
6. 探测/握手失败则回退现有 Bochs/VBE 路径，不破坏 QEMU。

### 4.5 需要在 VMware 环境配合采集/验证

- 用本轮新镜像在 VMware 启动一次，把 serial 落的 `debug.log` 回传：核对 GPU VID:DID/BAR0、VBE 分辨率/FB、`vbe_setmode` 返回（VMware 上 Bochs 端口应读回失败）。
- 花屏截图/录屏（阶段、形态、是否随缩放变化、复现概率）；宿主机显卡型号/驱动、是否双显卡/远程桌面；同镜像 QEMU 正常的对照记录。
- 前提：需在可观测的 VMware 桌面环境（绑到独立窗口/串口落盘）；当前自动化环境绑不到 VMware 窗口，无法自行实机调试 SVGA 驱动。

## 五、关键文件

- 内核/UI/网络：`haribote/bootpack.c`（主循环、鼠标全局、登录后桌面骨架）、`console.c`（控制台命令、SMB 命令、系统调用）、`ui.c`（文件管理器、运行框、我的文档、复制粘贴）、`file.c`（FAT32、路径解析、LFN）。
- 网络/加密：`net.c`（TCP 栈、rtl8139、收环、自旋兜底）、`smb2.c`（SMB2 客户端全链）、`crypt.c`/`ntlm.c`（MD4/MD5/HMAC/NTLMv2）。
- 驱动/启动：`drvreg.c`（驱动登记框架）、`pci.c`/`drvreg.c`、`about.c`（关于/授权）、`lang.c`（语言表）。
- 文档：`docs/SDK-外部程序对接规范.md`、`docs/文件后缀与类型约定.md`。
- 打包：`tools/mkdisk.py`（镜像/VHD，多级目录）、`tools/mkiso.py`（安装盘）。
- 历史调试脚本：工程根目录 `_*.py`（SMB 帧级排查、impacket 基线对照、QEMU 端到端驱动），属排查留档，非交付物。

## 六、版本演进（一句话）

Alpha 1.24 起按"任务栏/交互 → 网络 SMB/SSH → 驱动/64 位图形/Aero 等内核项"顺序推进；1.30 已补齐 LFN、驱动框架、鼠标 API 与打包子目录写入。底层协议栈、硬件驱动、独立进程模型等未闭环项的前置条件见第三节 C 表。

## 七、显示子系统跨显卡规划（虚拟机 + 真机 AMD/NVIDIA/Intel）

> 目标：显示子系统不能绑死 VMware 一家；后续真机要覆盖 AMD、NVIDIA、Intel 各家显卡。桌面/窗口合成只面对统一后端接口，具体由哪个后端出帧缓冲，启动探测时按 PCI 显示类（class 0x03）匹配。

### 7.1 后端分层

- **L1 兜底：BIOS VBE（VESA）LFB 通用帧缓冲** —— 所有虚拟机与真机的最大公约数；探测不到专用后端时一律回退到此。
- **L2 虚拟机后端**：Bochs BGA（QEMU `-vga std`，`0x1234:0x1111`）、VMware SVGA II（`0x15ad:0x0405`/旧 `0x0710`）、QXL（`0x1b36:0x000d`）、virtio-gpu（`0x1af4:0x1050`），按 PCI ID 匹配，走各自寄存器/FIFO。
- **L3 真机原生**：AMD（`0x1002`）、NVIDIA（`0x10de`）、Intel（`0x8086`）原生显卡驱动，长期 Backlog。

### 7.2 本轮已落地

- `video.c` 显示后端抽象骨架：PCI 显示类枚举、按 VID:DID 归类后端、访问器（fb/w/h/bpp/pitch/name）、串口诊断上报；后端表预留 VBE / Bochs / VMware / QXL / virtio / Native。
- VMware SVGA II 后端：探测握手（0x90000002）、BAR0 I/O 端口解析、BAR1 FB / BAR2 FIFO MMIO 基址、32bpp 模式配置、FIFO 初始化、UPDATE+SYNC 刷新；握手失败回退 VBE。
- `pnp.c` 补 VMware SVGA II（`0x0405`、`0x0710`）登记，枚举/lspci 可识别。
- 串口初始化提前到 `video_init` 之前，早期后端诊断可落盘。

### 7.2.1 关于"通用显示驱动"能做到什么程度（对照 Windows 模型）

- **Windows 也不是一个驱动全包**：底层是 WDDM 框架，上面挂各家厂商驱动包（AMD / NVIDIA / Intel）；只有一个 VGA 兼容兜底驱动负责出基础 2D 画面。通用的是"框架 + 兜底层"，不是单家驱动。
- **本系统可落地的通用层 = L1 VBE/VESA LFB**：经 BIOS INT 0x10 枚举标准 32bpp 模式、取线性帧缓冲地址，绘制层直接写 LFB。这层不挑设备，虚拟机和真机都能出基础 2D，是任何专用后端都探不到时的最大公约数兜底。
- **设备差异走可插拔后端（L2/L3）**：虚拟机 Bochs/VMware/QXL/virtio 按 PCI ID 各接一套寄存器/FIFO；真机 AMD/NVIDIA/Intel 原生另立驱动。抽象层统一 `set_mode/flush/fb` 接口，后端可增删，桌面合成不感知具体设备。
- **做不到的部分**：真机三家原生寄存器/GTT/命令环/微码互不通用，不存在一套通用代码直接驱动；开源 amdgpu/i915/Nouveau 也是分设备驱动，且均为 64 位大型栈。当前 32 位未分页内核承载不了，属长期 Backlog（见 7.5）。

### 7.3 现状缺口

1. 模式设定仍绑 Bochs 端口，未走通用 VBE 32bpp 后端；`asmhead.nas` `0x105`（8bit）与绘制层 32bpp 色深矛盾（见第四节根因）。通用兜底尚未在引导段枚举 32bpp LFB 模式。
2. 后端接入进度：VMware SVGA II 已挂 `set_mode` + 帧缓冲接管（`binfo->vram` 切后端 FB）+ FIFO `UPDATE/SYNC` 刷新；`svga_flush` 已挂到 `sheet_refreshsub` 脏矩形出口（其他后端空转）。Bochs BGA 仍走旧 `vbe_setmode` 端口路径。QXL/virtio 仅预留槽位。
3. 真机原生驱动栈未起步。

### 7.4 推进顺序

1. **VBE 通用后端**：引导/内核走 INT 0x10 枚举 32bpp LFB 模式取 FB，作为默认兜底（QEMU 可验证，也是真机各家显卡的兜底路径）。
2. **Bochs BGA 后端**：把现有 `vbe_setmode` 逻辑迁移进抽象层后端。
3. **VMware SVGA II 后端**：探测→握手→32bpp 帧缓冲→FIFO 刷新，失败回退 VBE（待 VMware 实机环境验证，步骤见 4.4）。
4. **QXL / virtio-gpu**：预留槽位，按需补后端。
5. **真机原生 AMD/NVIDIA/Intel**：长期 Backlog，见 7.5。

### 7.5 真机原生显卡边界与前置（#11 延伸）

- 各家原生驱动需要：MMIO 寄存器映射、GTT/GMMU 缓冲管理、命令环提交、显示引擎（CRTC/编码器/DDI）、电源与微码加载；开源参考 amdgpu / i915 / Nouveau / Mesa，均为 64 位大型内核栈。
- 当前内核：32 位、未分页、驱动栈/MMU 不成熟，短期无法承载原生驱动。
- 前置条件：64 位内核落地、MMU/MMIO 映射与中断驱动栈成熟、各厂商手册或开源源码移植、真机硬件测试环境。
- 在原生驱动就绪前，真机显示一律走 BIOS VBE 兜底后端。
