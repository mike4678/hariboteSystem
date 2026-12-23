; MyOS boot asm (stage 2)
; 由分区引导扇区加载到 0x10000 后执行
; TAB=4

[INSTRSET "i486p"]

VBEMODE	EQU		0x105			; 1024 x 768 x 8bit

BOTPAK	EQU		0x00280000		; 内核(bootpack)加载地址
DSKCAC	EQU		0x00100000

CYLS	EQU		0x0ff0
LEDS	EQU		0x0ff1
VMODE	EQU		0x0ff2
SCRNX	EQU		0x0ff4
SCRNY	EQU		0x0ff6
VRAM	EQU		0x0ff8
DISKLBA	EQU		0x0ffc			; 分区起始 LBA，由引导扇区填写
BOOTMODE EQU		0x0ff3			; 启动菜单选择：0=正常 1=安全 2=安全+网络 3=仅命令行

		ORG		0x10000

; ---- 启动选项：由内核 bootpack 的图形菜单决定（这里不再等待按键）----
		XOR		AX,AX
		MOV		DS,AX
		MOV		BYTE [BOOTMODE],0

; ---- VBE 设置 ----
		MOV		AX,0x9000
		MOV		ES,AX
		MOV		DI,0
		MOV		AX,0x4f00
		INT		0x10
		CMP		AX,0x004f
		JNE		scrn320

		MOV		AX,[ES:DI+4]
		CMP		AX,0x0200
		JB		scrn320

		MOV		CX,VBEMODE
		CMP		BYTE [BOOTMODE],0
		JE		vbe_sel
		MOV		CX,0x0103			; 安全模式：800 x 600 x 8bit
vbe_sel:
		MOV		AX,0x4f01
		INT		0x10
		CMP		AX,0x004f
		JNE		scrn320

		CMP		BYTE [ES:DI+0x19],8
		JNE		scrn320
		CMP		BYTE [ES:DI+0x1b],4
		JNE		scrn320
		MOV		AX,[ES:DI+0x00]
		AND		AX,0x0080
		JZ		scrn320

		MOV		CX,VBEMODE
		CMP		BYTE [BOOTMODE],0
		JE		vbe_set2
		MOV		CX,0x0103
vbe_set2:
		MOV		BX,CX
		OR		BX,0x4000
		MOV		AX,0x4f02
		INT		0x10
		MOV		BYTE [VMODE],8
		MOV		AX,[ES:DI+0x12]
		MOV		[SCRNX],AX
		MOV		AX,[ES:DI+0x14]
		MOV		[SCRNY],AX
		MOV		EAX,[ES:DI+0x28]
		MOV		[VRAM],EAX
		JMP		keystatus

scrn320:
		MOV		AL,0x13
		MOV		AH,0x00
		INT		0x10
		MOV		BYTE [VMODE],8
		MOV		WORD [SCRNX],320
		MOV		WORD [SCRNY],200
		MOV		DWORD [VRAM],0x000a0000

keystatus:
		MOV		AH,0x02
		INT		0x16
		MOV		[LEDS],AL

		MOV		AL,0xff
		OUT		0x21,AL
		NOP
		OUT		0xa1,AL

; ---- 键盘 / 鼠标控制器：打开键盘接口与鼠标(aux)接口 ----
		CALL	waitkbdout
		MOV		AL,0xae			; 打开键盘接口中断
		OUT		0x64,AL
		CALL	waitkbdout
		MOV		AL,0xa8			; 打开鼠标(aux)接口，否则鼠标一个字节都不会来
		OUT		0x64,AL
		CALL	waitkbdout

		CLI

; ---- A20 gate ----
		CALL	waitkbdout
		MOV		AL,0xd1
		OUT		0x64,AL
		CALL	waitkbdout
		MOV		AL,0xdf
		OUT		0x60,AL
		CALL	waitkbdout

; ---- 保护模式 ----
; 注意: 本段代码位于 0x10000，而 DS=0，16 位寻址无法直接访问 0x10000 以上的标号；
; 因此先把 GDT 指针（32 位线性地址）构建到低端内存 0x0600，再用 [0x0600] 装载
		MOV		EAX,GDT0
		MOV		[0x0602],EAX
		MOV		WORD [0x0600],8*3-1
		LGDT	[0x0600]
		MOV		EAX,CR0
		AND		EAX,0x7fffffff
		OR		EAX,0x00000001
		MOV		CR0,EAX
		JMP		pipelineflush
pipelineflush:
		MOV		AX,1*8
		MOV		DS,AX
		MOV		ES,AX
		MOV		FS,AX
		MOV		GS,AX
		MOV		SS,AX

; ---- 把内核搬到 0x00280000 ----
		MOV		ESI,bootpack
		MOV		EDI,BOTPAK
		MOV		EAX,[0x0500]				; sectors loaded by ipl32
		TEST		EAX,EAX
		JNZ			gotsecs
		MOV			EAX,512*2				; fallback: 512KB
gotsecs:
		SHL			EAX,9					; bytes
		MOV			ECX,bootpack
		SUB			ECX,0x10000			; offset of bootpack in image
		SUB			EAX,ECX
		CMP			EAX,0x00100000
		JBE			szok
		MOV			EAX,0x00100000
szok:
		ADD			EAX,3
		SHR			EAX,2
		MOV			ECX,EAX
		CALL	memcpy

; ---- 启动内核 ----
		MOV		EBX,BOTPAK
		MOV		ECX,[EBX+16]
		ADD		ECX,3
		SHR		ECX,2
		JZ		skip
		MOV		ESI,[EBX+20]
		ADD		ESI,EBX
		MOV		EDI,[EBX+12]
		CALL	memcpy
skip:
		MOV		ESP,[EBX+12]
		JMP		DWORD 2*8:0x0000001b

waitkbdout:
		IN		 AL,0x64
		AND		 AL,0x02
		IN		 AL,0x60
		JNZ		waitkbdout
		RET

memcpy:
		MOV		EAX,[ESI]
		ADD		ESI,4
		MOV		[EDI],EAX
		ADD		EDI,4
		SUB		ECX,1
		JNZ		memcpy
		RET

; ---- 实模式字符串输出（BIOS teletype）----
puts:
		PUSH	AX
		PUSH	BX
		PUSH	SI
puts_l:
		MOV		AL,[SI]
		CMP		AL,0
		JE		puts_e
		INC		SI
		MOV		AH,0x0e
		MOV		BX,0x0007
		INT		0x10
		JMP		puts_l
puts_e:
		POP		SI
		POP		BX
		POP		AX
		RET

msg_menu:
		DB		"MyOS 9.0  Boot Menu",0x0d,0x0a
		DB		"========================================",0x0d,0x0a
		DB		" 1) Start MyOS normally",0x0d,0x0a
		DB		" 2) Safe Mode   (800x600, no net, no NTFS, no wallpaper)",0x0d,0x0a
		DB		" 3) Safe Mode with Networking",0x0d,0x0a
		DB		" 4) Command line only",0x0d,0x0a
		DB		"----------------------------------------",0x0d,0x0a
		DB		"Press 1-4  (default = 1 after 5 seconds)",0x0d,0x0a
		DB		"",0x0d,0x0a
		DB		0
msg_sel:
		DB		"Booting option ",0

		ALIGNB	16
GDT0:
		RESB	8
		DW		0xffff,0x0000,0x9200,0x00cf
		DW		0xffff,0x0000,0x9a28,0x0047

		DW		0
GDTR0:
		DW		8*3-1
		DD		GDT0

		ALIGNB	16
bootpack:
