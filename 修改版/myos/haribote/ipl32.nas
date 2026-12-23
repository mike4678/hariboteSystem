; MyOS 分区引导扇区 (FAT32 VBR)
;  - 保留完整合法的 FAT32 BPB，可被 Windows/Linux 识别挂载
;  - 用 INT 13h AH=42h (LBA 扩展读) 把内核 haribote.sys 读入 0x10000
;  - 内核位置由镜像生成器回填到 dap (0x1B0) 处
; TAB=4

[INSTRSET "i486p"]
[BITS 16]
ORG 0x7e00

		JMP		entry
		NOP
		DB		"MYOSFAT "			; OEM 名称 (8)
		DW		512					; 每扇区字节数
		DB		1					; 每簇扇区数
		DW		32					; 保留扇区数
		DB		2					; FAT 个数
		DW		0					; 根目录项数(FAT32 必须 0)
		DW		0					; 总扇区数16(FAT32 必须 0)
		DB		0xf8				; 介质描述
		DW		0					; 每 FAT 扇区数16(FAT32 必须 0)
		DW		63					; 每磁道扇区数
		DW		255					; 磁头数
		DD		2048				; 隐藏扇区数(分区起始 LBA)
		DD		260096				; 总扇区数32 (生成器回填)
		DD		256000				; 每 FAT 扇区数32 (生成器回填)
		DW		0					; 扩展标志
		DW		0					; 文件系统版本
		DD		2					; 根目录起始簇
		DW		1					; FSInfo 扇区号
		DW		6					; 备份引导扇区号
		RESB	12					; 保留
		DB		0x80				; 驱动器号
		DB		0					; 保留
		DB		0x29				; 引导签名
		DD		0x4d594f53			; 卷序列号 "MYOS"
		DB		"MYOS       "		; 卷标 (11)
		DB		"FAT32   "			; 文件系统类型 (8)

entry:
		CLI
		XOR		AX,AX
		MOV		SS,AX
		MOV		SP,0x7C00
		MOV		DS,AX
		MOV		ES,AX
		STI

		MOV		SI,dap
		MOV		EAX,[dap+16]					; total sectors from mkdisk		MOV		[0x0500],EAX
readloop:
		MOV		EAX,[dap+16]			; 剩余扇区数
		TEST	EAX,EAX
		JZ		readdone
		CMP		EAX,127					; BIOS 单次最多 127 扇区
		JBE		havecnt
		MOV		EAX,127
havecnt:
		MOV		[dap+2],AX
		MOV		AH,0x42
		MOV		DL,0x80
		MOV		SI,dap
		INT		0x13
		JC		error
		MOVZX	EAX,WORD [dap+2]
		SUB		[dap+16],EAX			; 剩余 -= 本次
		ADD		[dap+8],EAX				; LBA += 本次
		SHL		EAX,5					; 本次*512/16 = 段增量
		ADD		[dap+6],AX				; 缓冲段 += 增量
		JMP		readloop
readdone:

; 把分区起始 LBA 交给内核 (0x0FFC)
; 注意: 不能取 dap+8（那是内核所在 LBA），要取 BPB 的“隐藏扇区数”(偏移 0x1C)
		MOV		EAX,[0x7e1c]
		MOV		[0x0ffc],EAX

; 远跳转到 0x1000:0x0000 = asmhead
		MOV		AX,0x1000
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
		DB		"MyOS: kernel load error",0x0a,0

; ---- 磁盘地址包，固定在扇区内偏移 0x1B0，供镜像生成器回填 ----
		RESB	0x7fb0-$
dap:
		DB		0x10,0
		DW		120					; 本次读取扇区数 (运行时填写)
		DW		0					; 缓冲偏移
		DW		0x1000				; 缓冲段 (运行时递增)
		DD		0					; LBA 低 32 位 (回填)
		DD		0					; LBA 高 32 位
		DD		0					; 剩余扇区总数 (回填)

		RESB	0x7ffe-$
		DB		0x55,0xaa
