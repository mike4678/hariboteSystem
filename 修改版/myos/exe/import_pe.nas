; MyOS 9.0 : IMPORT.EXE —— 带导入表的 PE32 可执行程序
; 通过 IAT 调用 MYDLL.DLL 导出的 my_add / my_mul / my_strlen
; 用户段基址 = img+0x1000，所以本程序 ORG 0；IAT 位于映像 RVA 0x2000 => 偏移 0x1000
[INSTRSET "i486p"]
[BITS 32]
ORG	0

IATADD	EQU		0x1000
IATMUL	EQU		0x1004
IATLEN	EQU		0x1008

		MOV		EDX,2
		MOV		EBX,msg0
		INT		0x40

; ---- 2 + 3 ----
		PUSH	3
		PUSH	2
		MOV		EAX,[IATADD]
		CALL	EAX
		ADD		ESP,8
		ADD		AL,0x30
		MOV		[res],AL
		MOV		EDX,2
		MOV		EBX,res
		INT		0x40

		MOV		EDX,2
		MOV		EBX,msg1
		INT		0x40

; ---- 2 * 3 ----
		PUSH	3
		PUSH	2
		MOV		EAX,[IATMUL]
		CALL	EAX
		ADD		ESP,8
		ADD		AL,0x30
		MOV		[res],AL
		MOV		EDX,2
		MOV		EBX,res
		INT		0x40

		MOV		EDX,2
		MOV		EBX,msg2
		INT		0x40

; ---- strlen("hello") ----
		PUSH	str1
		MOV		EAX,[IATLEN]
		CALL	EAX
		ADD		ESP,4
		ADD		AL,0x30
		MOV		[res],AL
		MOV		EDX,2
		MOV		EBX,res
		INT		0x40

		MOV		EDX,2
		MOV		EBX,msg3
		INT		0x40

		MOV		EDX,4
		INT		0x40
		JMP		$

msg0:	DB		"[import.exe] calling MYDLL.DLL exports:",0x0a,"  2+3    = ",0
msg1:	DB		0x0a,"  2*3    = ",0
msg2:	DB		0x0a,"  strlen(",0x22,"hello",0x22,") = ",0
msg3:	DB		0x0a,"  ok, DLL import + IAT binding works, exit via API 4.",0x0a,0
str1:	DB		"hello",0
res:	DB		"0",0
