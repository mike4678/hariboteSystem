; MyOS MBR : 读取主分区表，把分区引导扇区(VBR)加载到 0x7E00 并跳转
; TAB=4

[INSTRSET "i486p"]
[BITS 16]
ORG 0x7c00

		CLI
		XOR		AX,AX
		MOV		SS,AX
		MOV		SP,0x7C00
		MOV		DS,AX
		MOV		ES,AX
		STI

; 磁盘地址包准备在 0x0500
		MOV		WORD [0x0500],0x0010	; 包长度 16
		MOV		WORD [0x0502],1			; 读 1 个扇区
		MOV		WORD [0x0504],0			; 缓冲偏移
		MOV		WORD [0x0506],0x07e0	; 缓冲段 = 0x7E00
		MOV		AX,[0x7dc6]				; 分区1 起始 LBA(低16) : 0x7C00+0x1BE+8
		MOV		[0x0508],AX
		MOV		AX,[0x7dc8]				; 分区1 起始 LBA(高16)
		MOV		[0x050a],AX
		MOV		WORD [0x050c],0
		MOV		WORD [0x050e],0

		MOV		SI,0x0500
		MOV		AH,0x42					; 扩展读
		MOV		DL,0x80					; 第一块硬盘
		INT		0x13
		JC		error

		MOV		AX,0x07e0				; 远跳转到 VBR : 0x7E00
		PUSH	AX
		XOR		AX,AX
		PUSH	AX
		RETF

error:
		MOV		SI,msg
putloop:
		MOV		AL,[SI]
		ADD		SI,1
		CMP		AL,0
		JE		fin
		MOV		AH,0x0e
		MOV		BX,15
		INT		0x10
		JMP		putloop
fin:
		HLT
		JMP		fin

msg:
		DB		"MyOS: MBR read error",0x0a,0

		RESB	0x7dfe-$
		DB		0x55,0xaa
