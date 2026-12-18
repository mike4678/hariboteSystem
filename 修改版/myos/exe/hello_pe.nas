; MyOS 2.0 : PE32 示例程序 (位置无关, 无导入表)
; 只使用 MyOS 内置 INT 0x40 API:
;   edx=1 输出字符(eax)   edx=2 输出字符串(ebx)   edx=4 结束任务
[INSTRSET "i486p"]
[BITS 32]
ORG 0

		MOV		EDX,2
		MOV		EBX,msg1
		INT		0x40

		MOV		EDX,2
		MOV		EBX,msg2
		INT		0x40

		MOV		ECX,24
loop1:
		PUSH	ECX
		MOV		EDX,1
		MOV		EAX,'.'
		INT		0x40
		POP		ECX
		LOOP	loop1

		MOV		EDX,2
		MOV		EBX,msg3
		INT		0x40

		MOV		EDX,4			; 结束（不会返回）
		INT		0x40
		JMP		$

msg1:	DB		"Hello from HELLO.EXE - a PE32 image loaded by MyOS 2.0!",0x0a,0
msg2:	DB		"Working: ",0
msg3:	DB		" ok, exit through API 4.",0x0a,0

