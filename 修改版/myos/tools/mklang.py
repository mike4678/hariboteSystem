#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 haribote/lang.h + haribote/lang.c：中英双语字符串表。

中文转成 GBK 字节转义（源码保持 ASCII），英文直接写 ASCII。
用法：python tools/mklang.py
"""
import io
import os

# key: (中文, English)
STRINGS = {
    # 控制台
    "BOOT": ("MyOS 11.0 中文图形操作系统  (FAT32 / NTFS / MBR+GPT / PE)",
             "MyOS 11.0  GUI OS  (FAT32 / NTFS / MBR+GPT / PE)"),
    "ATAOK": ("ATA 硬盘就绪，FAT32 已挂载", "ATA disk ready, FAT32 mounted"),
    "NOFAT": ("FAT32 未挂载！", "FAT32 not mounted!"),
    "HELP1": ("命令：dir  df  type F  write F T  del F", "cmd: dir  df  type F  write F T  del F"),
    "HELP2": ("      files  fm  tasks  tm  view F  mode W H", "     files fm tasks tm view F mode W H"),
    "HELP3": ("      disk  part  panel  dev  time  paint  lang N", "     disk part panel dev time paint lang N"),
    "RUN": ("执行：", "Run: "),
    "NOTFOUND": ("文件不存在", "File not found"),
    "BADCMD": ("命令错误", "Bad command"),
    # 任务栏
    "TB_START": ("开始", "Start"),
    "TB_CONS": ("命令提示符", "Command Prompt"),
    "TB_FILES": ("文件", "Files"),
    "TB_TASKS": ("任务", "Tasks"),
    "TB_MODE": ("分辨率", "Display"),
    "UP": ("已运行", "up"),
    # 窗口标题
    "WIN_CONS": ("命令提示符", "Command Prompt"),
    "WIN_FM": ("我的电脑 - FAT32 本地磁盘", "My Computer - FAT32 Local Disk"),
    "WIN_TM": ("任务管理器", "Task Manager"),
    "WIN_VIEW": ("文本查看器", "Text Viewer"),
    "WIN_DISK": ("磁盘管理", "Disk Management"),
    "WIN_TIME": ("日期和时间", "Date and Time"),
    "WIN_CP": ("控制面板", "Control Panel"),
    "WIN_DEV": ("设备管理器", "Device Manager"),
    # 文件管理器
    "FM_NAME": ("名称", "Name"),
    "FM_SIZE": ("大小", "Size"),
    "FM_TYPE": ("类型", "Type"),
    "FM_KEYS": ("上下键 回车=打开 V=查看 Esc=关闭", "Up/Down Enter=Open V=View Esc=Close"),
    "FM_OPEN": ("打开", "Open"),
    "FM_VIEW": ("查看", "View"),
    "FM_REFRESH": ("刷新", "Refresh"),
    "FM_EDIT": ("编辑", "Edit"),
    "FM_HELP": ("帮助", "Help"),
    "FM_ADDR": ("地址", "Address"),
    "FM_PATH": ("我的电脑 > FAT32 (本地磁盘)", "My Computer > FAT32 (Local Disk)"),
    "FM_OBJ": ("个对象", "objects"),
    "FM_SEL": ("选中", "Selected"),
    "FM_TIPS": ("双击打开  Esc 关闭", "Double-click to open   Esc to close"),
    "FM_NODIR": ("暂不支持进入子目录", "Sub-directory not supported yet"),
    "FM_T_DIR": ("文件夹", "Folder"),
    "FM_T_APP": ("应用程序", "Application"),
    "FM_T_EXE": ("EXE 程序", "EXE program"),
    "FM_T_SYS": ("系统文件", "System file"),
    "FM_T_TXT": ("文本文档", "Text document"),
    # 桌面图标
    "DI_PC": ("我的电脑", "My Computer"),
    "DI_TASKS": ("任务管理器", "Task Manager"),
    "DI_CONS": ("命令提示符", "Command Prompt"),
    "DI_DISK": ("磁盘管理", "Disk Mgmt"),
    "DI_CP": ("控制面板", "Control Panel"),
    "DI_DEV": ("设备管理器", "Device Mgmt"),
    "DI_TIME": ("日期时间", "Date/Time"),
    # 开始菜单
    "SM_MODE": ("切换分辨率", "Switch resolution"),
    "SM_VER": ("MyOS 11.0 中文版", "MyOS 11.0"),
    "SM_LANG": ("语言 / Language", "Language"),
    # 任务管理器
    "TM_ID": ("号", "ID"),
    "TM_NAME": ("任务名", "Task"),
    "TM_LV": ("层", "Lv"),
    "TM_PRI": ("优", "Pri"),
    "TM_STATE": ("状态", "State"),
    "TM_TSS": ("类型", "Type"),
    "TM_TSK": ("任务", "Tasks"),
    "TM_FREE": ("空闲", "Free"),
    "TM_TOTAL": ("总内存", "RAM"),
    "C_KERNEL": ("内核", "Kernel"),
    "C_TASK": ("任务", "Task"),
    "C_CONS": ("控制台", "Console"),
    "C_APP": ("程序", "App"),
    "TM_KEYS": ("任务列表  Esc=关闭", "Task list   Esc=Close"),
    "TM_RUN": ("运行", "Running"),
    "TM_SLEEP": ("休眠", "Sleep"),
    "TM_APP": ("应用", "App"),
    "TM_SYS": ("系统", "System"),
    # 文本查看器
    "VIEW_KEYS": ("上下键翻页  Esc=关闭", "Up/Down page   Esc=Close"),
    "VIEW_NF": ("文件不存在或太大", "File missing or too large"),
    # 启动画面
    "SPL1": ("正在启动 MyOS 11.0 中文版 ...", "Starting MyOS 11.0 ..."),
    "SPL2": ("检测显卡与显示模式 ...", "Detecting display adapter ..."),
    "SPL3": ("初始化内存与任务调度 ...", "Initializing memory and tasks ..."),
    "SPL4": ("读取 ATA 硬盘 ...", "Reading ATA disk ..."),
    "SPL5": ("挂载 FAT32 / NTFS 文件系统 ...", "Mounting FAT32 / NTFS ..."),
    "SPL6": ("载入中文字库 ...", "Loading CJK font ..."),
    "SPL7": ("启动图形桌面 ...", "Starting desktop ..."),
    "SPL8": ("检测网卡 (RTL8139) ...", "Detecting NIC (RTL8139) ..."),
    # 网络
    "WIN_NET": ("网络状态", "Network"),
    "DI_NET": ("网络", "Network"),
    "SM_NET": ("网络", "Network"),
    "WIN_PAINT": ("画图", "Paint"),
    "DI_PAINT": ("画图", "Paint"),
    "SM_PAINT": ("画图", "Paint"),
    "PT_PEN": ("画笔", "Pen"),
    "PT_LINE": ("直线", "Line"),
    "PT_RECT": ("矩形", "Rect"),
    "PT_CIRC": ("圆", "Circle"),
    "PT_CLR": ("清空", "Clear"),
    "PT_DEMO": ("演示", "Demo"),
    "PT_GDI": ("图示：网格 / 正弦曲线 / 圆 / 多边形 / 渐变 / 圆角矩形（GDI 图元）",
        "GDI: grid / sine / circle / polygon / gradient / round rect"),
    "CP_NET": ("网络", "Network"),
    "DEV_NET": ("网络适配器", "Network adapter"),
    "NET_ADAPTER": ("适配器", "Adapter"),
    "NET_STATE": ("状态", "Status"),
    "NET_UP": ("已联网", "Connected"),
    "NET_DOWN": ("未连接（未检测到网卡）", "Disconnected (no NIC)"),
    "NET_MAC": ("MAC 地址", "MAC address"),
    "NET_IP": ("IP 地址", "IP address"),
    "NET_MASK": ("子网掩码", "Subnet mask"),
    "NET_GW": ("默认网关", "Gateway"),
    "NET_DNS": ("DNS 服务器", "DNS server"),
    "NET_TRAFFIC": ("流量统计", "Traffic"),
    "NET_TX": ("发送", "Sent"),
    "NET_RX": ("接收", "Received"),
    "NET_DHCP": ("重新获取地址", "Renew address"),
    "NET_PING": ("Ping 网关", "Ping gateway"),
    "NET_WEB": ("Ping DNS", "Ping DNS"),
    "NET_DNSQ": ("DNS 解析", "Resolve DNS"),    "NET_BUSY": ("正在处理 ...", "Working ..."),
    "NET_OK": ("成功", "OK"),
    "NET_FAIL": ("失败", "Failed"),
    "NET_NOIP": ("未获取到 IP 地址", "No IP address"),
    "NET_RES": ("结果", "Result"),
    "NET_TIP": ("点按钮执行  Esc 关闭", "Click a button   Esc to close"),
    "NET_SRC": ("网络协议栈：ARP / IP / ICMP / UDP / TCP / DHCP / DNS / HTTP",
                "Stack: ARP / IP / ICMP / UDP / TCP / DHCP / DNS / HTTP"),
    # 磁盘管理
    "DK_TOTAL": ("磁盘总容量", "Total disk"),
    "DK_MAP": ("分区图（按容量比例）", "Partition map (by size)"),
    "DK_PART": ("分区", "Partition"),
    "DK_USED": ("已用", "Used"),
    "DK_FREE": ("可用", "Free"),
    "DK_NEW": ("新建分区", "New"),
    "DK_DEL": ("删除分区", "Delete"),
    "DK_FMT": ("格式化", "Format"),
    "DK_MNT": ("挂载", "Mount"),
    "DK_REF": ("刷新", "Refresh"),
    "DK_CONFIRM": ("再点一次确认！", "Click again to confirm!"),
    "DK_NOFREE": ("没有足够的可用空间", "Not enough free space"),
    "DK_UNFMT": ("未格式化", "Unformatted"),
    "DK_MBR": ("分区表已改写，重启后生效", "Partition table written"),
    "DK_FMTOK": ("格式化完成（FAT32）", "Formatted as FAT32"),
    "DK_FMTBAD": ("格式化失败", "Format failed"),
    "DK_MNTOK": ("已挂载该分区", "Partition mounted"),
    "DK_MNTBAD": ("该分区无法挂载", "Cannot mount this partition"),
    "DK_FREE_SP": ("空闲空间", "Free space"),
    "DK_SEL": ("选中", "Selected"),
    "DK_NOPART": ("没有分区", "No partition"),
    "DK_T_FAT": ("FAT32", "FAT32"),
    "DK_T_NTFS": ("NTFS", "NTFS"),
    "DK_T_OTHER": ("其它", "Other"),
    "DK_T_EMPTY": ("未分配", "Unallocated"),
    "DK_TOGPT": ("转 GPT", "To GPT"),
    "DK_GPTTOK": ("已转成 GPT 分区表（含备份头）", "Converted to GPT (with backup)"),
    "DK_GPTALR": ("当前已经是 GPT 分区表", "Already GPT"),
    "DK_GPTBAD": ("转换失败：磁盘上没有分区", "Convert failed: no partition"),
    # 日期时间
    "DT_NOW": ("当前时间", "Current time"),
    "DT_TZ": ("时区", "Time zone"),
    "DT_TIPS": ("点选时区立即生效  Esc 关闭", "Click a zone to apply   Esc to close"),
    "DT_DATE": ("日期", "Date"),
    "DT_CLOCK": ("时间", "Time"),
    # 时区名
    "TZ0": ("北京  UTC+8", "Beijing  UTC+8"),
    "TZ1": ("东京  UTC+9", "Tokyo  UTC+9"),
    "TZ2": ("悉尼  UTC+10", "Sydney  UTC+10"),
    "TZ3": ("迪拜  UTC+4", "Dubai  UTC+4"),
    "TZ4": ("莫斯科  UTC+3", "Moscow  UTC+3"),
    "TZ5": ("巴黎  UTC+1", "Paris  UTC+1"),
    "TZ6": ("伦敦  UTC+0", "London  UTC+0"),
    "TZ7": ("纽约  UTC-5", "New York  UTC-5"),
    "TZ8": ("洛杉矶  UTC-8", "Los Angeles  UTC-8"),
    # 星期
    "WD0": ("星期一", "Mon"),
    "WD1": ("星期二", "Tue"),
    "WD2": ("星期三", "Wed"),
    "WD3": ("星期四", "Thu"),
    "WD4": ("星期五", "Fri"),
    "WD5": ("星期六", "Sat"),
    "WD6": ("星期日", "Sun"),
    # 控制面板
    "CP_DISPLAY": ("显示", "Display"),
    "CP_DATETIME": ("日期时间", "Date/Time"),
    "CP_LANG": ("语言", "Language"),
    "CP_DISK": ("磁盘管理", "Disks"),
    "CP_DEV": ("设备管理器", "Devices"),
    "CP_SYS": ("系统信息", "System"),
    "CP_HINT": ("双击图标打开  Esc 关闭", "Double-click an icon   Esc to close"),
    "CP_RES": ("分辨率", "Resolution"),
    "CP_RES_HINT": ("点一下切换一档", "Click to cycle"),
    "CP_LANG_HINT": ("界面语言", "Display language"),
    # 设备管理器
    "DEV_NAME": ("设备", "Device"),
    "DEV_TYPE": ("类型", "Type"),
    "DEV_STAT": ("状态", "Status"),
    "DEV_OK": ("工作正常", "Working properly"),
    "DEV_NA": ("未检测到", "Not present"),
    "DEV_CPU": ("处理器", "Processor"),
    "DEV_MEM": ("内存", "Memory"),
    "DEV_DISP": ("显示适配器", "Display adapter"),
    "DEV_KBD": ("键盘", "Keyboard"),
    "DEV_MOUSE": ("鼠标", "Mouse"),
    "DEV_DISK": ("磁盘驱动器", "Disk drive"),
    "DEV_VOL": ("存储卷", "Storage volume"),
    "DEV_TIMER": ("系统定时器", "System timer"),
    "DEV_PIC": ("中断控制器", "Interrupt controller"),
    "DEV_FONT": ("中文字库", "CJK font"),
    "DEV_PROP": ("属性", "Properties"),
    "DEV_MODEL": ("型号", "Model"),
    "DEV_INFO": ("说明", "Details"),
    "DEV_TREE": ("设备列表", "Device tree"),
    # 语言
    "LANG_TITLE": ("界面语言", "Display language"),
    "LANG_ZH": ("中文（简体）", "Chinese (Simplified)"),
    "LANG_EN": ("英文", "English"),
    "LANG_TIPS": ("选择后立即生效", "Takes effect immediately"),
    # 系统信息
    "SYS_VER": ("版本", "Version"),
    "SYS_MEM": ("内存", "Memory"),
    "SYS_DISK": ("磁盘", "Disk"),
    "SYS_TASK": ("任务数", "Tasks"),
    "SYS_RES": ("分辨率", "Resolution"),
    "SYS_OK": ("正常", "OK"),
    # ---- v7 : 窗口按钮 / 右键菜单 / 子目录 / 注册表 / 关机 ----
    "SM_ABOUT": ("关于 MyOS", "About MyOS"),
    "SM_SHUT": ("关机", "Shut Down"),
    "WIN_ABOUT": ("关于 MyOS", "About MyOS"),
    "WIN_REG": ("注册表编辑器", "Registry Editor"),
    "DI_REG": ("注册表", "Registry"),
    "CP_REG": ("注册表", "Registry"),
    "CP_ABOUT": ("关于本机", "About"),
    "FM_UP": ("向上", "Up"),
    "FM_NEW": ("新建", "New"),
    "FM_NEWF": ("新建文件", "New File"),
    "FM_NEWD": ("新建文件夹", "New Folder"),
    "FM_DEL": ("删除", "Delete"),
    "FM_PROMPT_FILE": ("新文件名（8.3 格式）回车确认 Esc 取消", "New file name (8.3) Enter=OK Esc=Cancel"),
    "FM_PROMPT_DIR": ("新文件夹名（8.3 格式）回车确认 Esc 取消", "New folder name (8.3) Enter=OK Esc=Cancel"),
    "FM_CREATED": ("已创建", "Created"),
    "FM_DELETED": ("已删除", "Deleted"),
    "FM_ERR": ("操作失败", "Operation failed"),
    "FM_DELDIR": ("目录非空或无法删除", "Folder not empty or cannot delete"),
    "FM_EXE_ROOT": ("请返回根目录再运行程序", "Go back to root to run programs"),
    "FM_EMPTYDIR": ("空文件夹", "Empty folder"),
    "FM_PATH_ROOT": ("我的电脑 > FAT32 (本地磁盘)", "My Computer > FAT32 (Local Disk)"),
    "MN_REFRESH": ("刷新", "Refresh"),
    "MN_OPEN": ("打开", "Open"),
    "MN_VIEW": ("查看", "View"),
    "MN_DELETE": ("删除", "Delete"),
    "MN_TASKS": ("任务管理器", "Task Manager"),
    "MN_DISPLAY": ("显示设置", "Display Settings"),
    "MN_ABOUT": ("关于", "About"),
    "MN_SHUT": ("关机", "Shut Down"),
    "MN_PAINT": ("画图", "Paint"),
    "MN_PROP": ("属性", "Properties"),
    "AB_L1": ("版本 9.0   基于《30天自制操作系统》harib27f 改造", "Version 9.0   Based on harib27f"),
    "AB_L2": ("32 位保护模式 · 自写引导 · FAT32 读写 · NTFS 只读", "32-bit protected mode, own boot loader, FAT32 rw, NTFS ro"),
    "AB_L3": ("图形界面 · 内核 GDI · TCP/IP 协议栈 · 中文点阵", "GUI, kernel GDI, TCP/IP stack, CJK bitmap font"),
    "AB_L4": ("窗口管理 · 文件管理器 · 注册表 · 多国时区", "Window manager, file manager, registry, time zones"),
    "AB_L5": ("没有用 Linux，也没有用任何现成内核。", "No Linux, no third-party kernel."),
    "AB_KERNEL": ("内核", "Kernel"),
    "AB_MEM": ("内存", "Memory"),
    "AB_DISK": ("文件系统", "File system"),
    "AB_TASK": ("任务数", "Tasks"),
    "AB_UPTIME": ("已运行", "Uptime"),
    "REG_NAME": ("键", "Key"),
    "REG_VAL": ("值", "Value"),
    "REG_HINT": ("输入 键=值 回车写入并保存到 REG.DAT", "Type key=value then Enter (saved to REG.DAT)"),
    "REG_SAVED": ("已保存", "Saved"),
    "REG_BAD": ("格式错误，应为 键=值", "Bad format, use key=value"),
    "REG_SYS": ("系统", "System"),
    "REG_BOOT": ("启动次数", "Boot count"),
    "REG_USER": ("用户名", "User name"),
    "REG_HOST": ("计算机名", "Computer name"),
    "SHUT_MSG": ("正在关机…", "Shutting down..."),
    "SHUT_BYE": ("感谢使用 MyOS", "Thanks for using MyOS"),
    "AB_OK": ("确定", "OK"),
    # v9
    "MN_WALL": ("更换壁纸", "Change wallpaper"),
    "BM_SAFE": ("安全模式", "Safe Mode"),
    "BM_SAFENET": ("安全模式 + 网络", "Safe Mode+Net"),
    "PE_DLL": ("动态链接库", "DLL library"),
    "PE_IMP": ("含导入表", "with imports"),
    "PE_NODLL": ("找不到依赖的 DLL", "Required DLL not found"),
    "PE_DLLOK": ("已加载 DLL", "DLL loaded"),
    # v9 启动菜单
    "BM_TITLE": ("MyOS 2026 启动选项", "MyOS 2026 Boot Options"),
    "BM_1": ("MyOS 2026", "MyOS 2026"),
    "BM_2": ("安全模式（不加载网络 / 不画壁纸）", "Safe Mode (no network, no wallpaper)"),
    "BM_3": ("带网络的安全模式", "Safe Mode with Networking"),
    "BM_4": ("仅命令行模式", "Command line only"),
    "BM_HINT": ("上下键选择   Enter 确认   也可直接按 1-4   F8 高级选项", "Up/Down select   Enter ok   or press 1-4   F8 advanced"),    "BM_AUTO": ("秒后自动启动", "s to auto start"),
    # v13 回收站
    "DI_BIN": ("回收站", "Recycle Bin"),
    "RB_TITLE": ("回收站", "Recycle Bin"),
    "RB_EMPTY": ("回收站是空的", "Recycle Bin is empty"),
    "RB_RESTORE": ("还原", "Restore"),
    "RB_DELETE": ("删除", "Delete"),
    "RB_EMPTYALL": ("清空", "Empty"),
    "RB_HINT": ("上下键选择   Enter 还原   Del 彻底删除   C 清空回收站", "Up/Down select   Enter restore   Del delete   C empty bin"),
    "RB_DONE": ("已还原到根目录", "Restored to root"),
    "RB_GONE": ("已彻底删除", "Permanently deleted"),
    # v13 文件搜索
    "DI_SEARCH": ("搜索", "Search"),
    "SR_TITLE": ("文件搜索", "File Search"),
    "SR_FIND": ("搜索", "Find"),
    "SR_HINT": ("输入关键字后按 Enter 或点「搜索」", "Type a keyword then press Enter"),
    "SR_NONE": ("没有匹配的文件", "No matching files"),
}


def esc(s):
    """逐字节输出，每个字节单独一个字符串字面量，避免 \\xNN 粘连到下一个字符。"""
    b = s.encode("gbk")
    return " ".join('"\\x%02x"' % c for c in b)


def cstr(s, lang):
    if lang == 0:
        return esc(s)
    out = []
    for ch in s:
        o = ord(ch)
        if o > 126:
            raise ValueError("English string must be ASCII: %r" % s)
        if ch == '"':
            out.append('\\"')
        elif ch == '\\':
            out.append('\\\\')
        else:
            out.append(ch)
    return '"%s"' % "".join(out)


STRINGS.update({
    # ---- 服务 ----
    "SVC_TITLE": ("服务", "Services"),
    "SVC_NAME": ("名称", "Name"),
    "SVC_STATE": ("状态", "Status"),
    "SVC_STARTTYPE": ("启动类型", "Startup"),
    "SVC_RUNNING": ("正在运行", "Running"),
    "SVC_STOPPED": ("已停止", "Stopped"),
    "SVC_AUTO": ("自动", "Automatic"),
    "SVC_MANUAL": ("手动", "Manual"),
    "SVC_DISABLED": ("已禁用", "Disabled"),
    "SVC_START": ("启动", "Start"),
    "SVC_STOP": ("停止", "Stop"),
    "SVC_REFRESH": ("刷新", "Refresh"),
    "SVC_DESC": ("描述", "Description"),
    # ---- 组策略 ----
    "GP_TITLE": ("组策略", "Group Policy"),
    "GP_COMP": ("计算机配置", "Computer"),
    "GP_USER": ("用户配置", "User"),
    "GP_ENABLED": ("已启用", "Enabled"),
    "GP_DISABLED": ("已禁用", "Disabled"),
    "GP_NOTCONF": ("未配置", "Not configured"),
    "GP_APPLY": ("应用", "Apply"),
    "GP_POLICY": ("策略", "Policy"),
    "GP_STATE": ("状态", "State"),
    # ---- 计划任务 ----
    "SCH_TITLE": ("计划任务", "Task Scheduler"),
    "SCH_NEW": ("新建任务", "New Task"),
    "SCH_NAME": ("任务名", "Task name"),
    "SCH_CMD": ("命令", "Command"),
    "SCH_EVERY": ("间隔(秒)", "Every (s)"),
    "SCH_ENABLE": ("启用", "Enable"),
    "SCH_DISABLE": ("禁用", "Disable"),
    "SCH_DELETE": ("删除", "Delete"),
    "SCH_LAST": ("上次运行", "Last run"),
    # ---- 用户 ----
    "USR_TITLE": ("用户账户", "User Accounts"),
    "USR_NAME": ("用户名", "User name"),
    "USR_FULL": ("全名", "Full name"),
    "USR_PASS": ("密码", "Password"),
    "USR_NEW": ("新建用户", "New user"),
    "USR_DEL": ("删除", "Delete"),
    "USR_LOGIN": ("登录", "Sign in"),
    "USR_LOGOFF": ("注销", "Sign out"),
    "USR_SWITCH": ("切换用户", "Switch user"),
    "USR_WELCOME": ("欢迎", "Welcome"),
    "USR_FIRSTRUN": ("首次运行：请先创建用户", "First run: create a user"),
    "USR_PASSERR": ("密码错误", "Wrong password"),
    "USR_TYPE": ("类型", "Type"),
    "USR_AVATAR": ("头像", "Picture"),
    "USR_STD": ("标准用户", "Standard user"),
    "USR_ADM": ("管理员", "Administrator"),
    "USR_CREATE": ("创建", "Create"),
    "USR_LOGONAS": ("当前用户", "Signed in as"),
    # ---- 任务管理器 ----
    "TM_TAB_PROC": ("进程", "Processes"),
    "TM_TAB_PERF": ("性能", "Performance"),
    "TM_TAB_START": ("启动", "Startup"),
    "TM_TAB_USER": ("用户", "Users"),
    "TM_CPU": ("CPU 使用率", "CPU usage"),
    "TM_MEM": ("内存使用率", "Memory"),
    "TM_DISK": ("磁盘使用率", "Disk usage"),
    "TM_DISKINFO": ("磁盘", "Disk"),
    "TM_NET": ("网络", "Network"),
    "TM_END": ("结束任务", "End task"),
    "TM_LOGGED": ("登录用户", "Signed-in user"),
    "TM_STATUS": ("状态", "Status"),
    # ---- 菜单 ----
    "MENU_SVC": ("服务", "Services"),
    "MENU_GP": ("组策略", "Group Policy"),
    "MENU_SCH": ("计划任务", "Task Scheduler"),
    "MENU_USERS": ("用户账户", "User Accounts"),
    "SYS_SESSION": ("会话", "Session"),
    # ---- 服务描述 ----
    "SVC_D_NET": ("网络服务（TCP/IP、DHCP、DNS）", "Network (TCP/IP, DHCP, DNS)"),
    "SVC_D_TIME": ("系统时间与时钟服务", "System time service"),
    "SVC_D_FTP": ("FTP 文件传输服务", "FTP file transfer"),
    "SVC_D_SSH": ("SSH / Telnet 远程终端", "SSH / Telnet remote shell"),
    "SVC_D_SMB": ("SMB / CIFS 共享访问", "SMB / CIFS share access"),
    "SVC_D_AUDIO": ("音频输出（SB16 声卡）", "Audio output (SB16)"),
    "SVC_D_SCHED": ("计划任务调度服务", "Task scheduler"),
    "SVC_D_PRINT": ("打印队列（未装打印机）", "Print queue (no printer)"),
    "SVC_HINT": ("↑↓ 选择服务，Enter 启动/停止，也可用下方按钮", "Up/Down select, Enter start/stop"),
    "SVC_CANNOT": ("该服务已被禁用，请先把启动类型改为自动或手动", "Service is disabled"),
    # ---- 组策略 ----
    "GP_HINT": ("Enter 或双击切换 启用/禁用，点「应用」写入磁盘", "Enter toggles, Apply saves"),
    "GP_WALL": ("允许更换桌面壁纸", "Allow wallpaper change"),
    "GP_TASKMGR": ("允许使用任务管理器", "Allow Task Manager"),
    "GP_CMDLINE": ("允许打开命令行", "Allow command prompt"),
    "GP_CTRLPANEL": ("允许打开控制面板", "Allow Control Panel"),
    "GP_NET": ("允许联网访问", "Allow network access"),
    "GP_USERS": ("允许创建新用户", "Allow creating users"),
    "GP_SHUTDOWN": ("允许关机/重启", "Allow shutdown"),
    "GP_REGS": ("允许编辑注册表", "Allow registry editor"),
    # ---- 计划任务 ----
    "SCH_HINT": ("↑↓ 选择，Space 启用/禁用，Del 删除，N 新建", "Up/Down, Space toggle, Del remove, N new"),
    "SCH_TOTAL": ("任务数", "Tasks"),
    "SCH_ON": ("已启用", "Enabled"),
    "SCH_OFF": ("已禁用", "Disabled"),
    "SCH_EMPTY": ("还没有计划任务，点「新建任务」", "No tasks yet"),
    "SCH_NEWT": ("新建计划任务", "New scheduled task"),
    "SCH_ADD": ("添加", "Add"),
    # ---- 任务管理器 ----
    "TM_PHYS": ("物理内存", "Physical memory"),
    "TM_RX": ("接收", "Received"),
    "TM_TX": ("发送", "Sent"),
    "TM_PID": ("PID", "PID"),
    "TM_TASKNAME": ("任务名称", "Task name"),
    "TM_PRIO": ("优先级", "Priority"),
    "TM_USED": ("已用", "Used"),
    "TM_DISKUSE": ("磁盘使用率", "Disk usage"),
    "TM_DISKFREE": ("剩余", "Free"),
    "TM_STARTNAME": ("启动项", "Startup item"),
    "TM_USERNAME": ("用户", "User"),
    "TM_LOGOFF": ("注销", "Sign out"),
    "TM_SWITCHU": ("切换用户", "Switch user"),
    "TM_NOLOGON": ("当前只有这一个登录会话", "Only one session"),
    "TM_CPUPERF": ("CPU 使用率历史（最近 60 秒）", "CPU usage history (60s)"),
    "TM_MEMMB": ("MB", "MB"),
})



STRINGS.update({
    "PR_NAME": ("文件名", "File name"),
    "PR_TYPE": ("类型", "Type"),
    "PR_LOC": ("位置", "Location"),
    "PR_SIZE": ("大小", "Size"),
    "PR_DISK": ("占用空间", "On disk"),
    "PR_CREATED": ("创建时间", "Created"),
    "PR_MODIFIED": ("修改时间", "Modified"),
    "PR_ACCESSED": ("访问时间", "Accessed"),
    "PR_ATTR": ("属性", "Attributes"),
    "PR_RO": ("只读", "Read-only"),
    "PR_HID": ("隐藏", "Hidden"),
    "PR_SYS": ("系统", "System"),
    "PR_ARC": ("存档", "Archive"),
    "PR_OK": ("确定", "OK"),
    "PR_CANCEL": ("取消", "Cancel"),
    "PR_APPLY": ("应用", "Apply"),
    "PR_OPENWITH": ("打开方式", "Open with"),
    "PR_CHANGE": ("更改(C)...", "Change(C)..."),
    "PR_TAB_GENERAL": ("常规", "General"),
    "PR_ERR_EXIST": ("已存在同名文件", "A file with that name already exists"),
    "PR_ERR_NAME": ("文件名无效", "Invalid file name"),
    "PR_ERR_RENAME": ("重命名失败", "Rename failed"),
})


STRINGS.update({
    "FM_T_DLL": ("动态链接库", "DLL"),
    "FM_T_IMG": ("图片文件", "Image"),
    "FM_T_WAV": ("音频文件", "Audio"),
    "MN_COPY": ("复制", "Copy"),
    "MN_PASTE": ("粘贴", "Paste"),
    "WIN_RUN": ("运行", "Run"),
})

STRINGS.update({
    "MN_RENAME": ("重命名", "Rename"),
})

def main():
    base = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "haribote")
    keys = sorted(STRINGS)
    n = len(keys)

    h = ["/* lang.h : generated by tools/mklang.py - do not edit */",
         "#ifndef _LANG_H_", "#define _LANG_H_", "",
         "/* 0 = Chinese (GBK), 1 = English */",
         "#define L_N %d" % n,
         "extern char *lang_tab[2][L_N];", "extern int lang_cur;", ""]
    for i, k in enumerate(keys):
        h.append("#define L_%s (lang_tab[lang_cur][%d])" % (k, i))
    h.append("")
    h.append("#endif")
    with io.open(os.path.join(base, "lang.h"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(h) + "\n")

    c = ["/* lang.c : generated by tools/mklang.py - do not edit */",
         '#include "bootpack.h"', "",
         "char *lang_tab[2][L_N] = {"]
    for lang in (0, 1):
        c.append("\t{")
        for k in keys:
            c.append("\t\t%s," % cstr(STRINGS[k][lang], lang))
        c.append("\t}%s" % ("," if lang == 0 else ""))
    c.append("};")
    c.append("")
    with io.open(os.path.join(base, "lang.c"), "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(c) + "\n")
    print("wrote lang.h / lang.c :", n, "strings x 2 languages")


if __name__ == "__main__":
    main()
