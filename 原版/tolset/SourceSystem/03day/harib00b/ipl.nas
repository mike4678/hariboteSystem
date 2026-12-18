; haribote-ipl
; TAB=4

		ORG		0x7c00			; 指明程序的装载地址

; 以下记述用于FAT12标准的软盘

		JMP		entry
		DB		0x90
		DB		"SourceSY"		; 启动区的名称，可以是任意的字符串(8字节)
		DW		512			; 每个扇区(Sector)的大小(必须为512字节)
		DB		1			; 簇(Cluster)的大小(必须为1个扇区)
		DW		1			; FAT的起始位置(一般从第一个扇区开始)
		DB		2			; FAT的个数(必须为2)
		DW		128			; 根目录大小(一般设置224)
		DW		10800			; 磁盘大小(2880扇区)
		DB		0xf1			; 磁盘类型
		DW		52			; FAT长度
		DW		128			; 每磁道多少扇区
		DW		2			; 磁头数
		DD		0			; 不使用的分区
		DD		2880			; 重写一次磁盘大小
		DB		0,0,0x29		; 意义不明
		DD		0xffffffff		; 卷标
		DB		"SourceSys  "	        ; 磁盘名称(11字节)
		DB		"FAT32   "		; 磁盘格式名称(8字节)
		RESB	18				; 先空出18字节

; 程序核心

entry:
		MOV		AX,0			; 初始化寄存器
		MOV		SS,AX
		MOV		SP,0x7c00
		MOV		DS,AX
		MOV		ES,AX
		MOV		SI,0			; 记录失败次数寄存器

; 僨傿僗僋傪撉傓

		MOV		AX,0x0820
		MOV		ES,AX
		MOV		CH,0			; 柱面0
		MOV		DH,0			; 磁头0
		MOV		CL,2			; 扇区2

		MOV		AH,0x02			; AH=0x02 : 读盘
		MOV		AL,1			; 1个扇区
		MOV		BX,0
		MOV		DL,0x00			; A驱动器
		INT		0x13			; 调用磁盘BIOS
                JNC		fin			; 没出错的话跳转到fin
		ADD		SI,1			; SI加1
		CMP		SI,5			; 比较SI与5
		JAE		error			; SI >= 5 跳转到error
		MOV		AH,0x00
		MOV		DL,0x00			; A驱动器
		INT		0x13			; 重置驱动器
		JMP		retry
		JC		error

; 撉傒廔傢偭偨偗偳偲傝偁偊偢傗傞偙偲側偄偺偱怮傞

fin:
		HLT						; 让CPU停止；等待指令
		JMP		fin				; 无限循环

error:
		MOV		SI,msg
putloop:
		MOV		AL,[SI]
		ADD		SI,1			; 给S1加1
		CMP		AL,0
		JE		fin
		MOV		AH,0x0e			; 显示一个文字
		MOV		BX,15			; 指定字符颜色
		INT		0x10			; 调用显卡BIOS
		JMP		putloop
msg:
		DB		0x0a, 0x0a, 0x0a	; 换行三次
		DB		"Hello, Microsoft"
		DB		0x0a, 0x0a		; 换行
		DB		"SourceSystem"
		DB		0x0a			; 换行
		DB		0

		RESB	0x7dfe-$		; 剩下部分用0*00填写，直到0x07dfe

		DB		0x55, 0xaa

