; MyOS 9.0 : MYDLL.DLL 源码（PE32 动态链接库，导出 3 个函数）
; 约定：函数位于映像内偏移 0 / 16 / 32，cdecl 调用（调用者清栈）
; DLL 内不使用全局变量（DS 基址属于主程序），只用参数与栈
[INSTRSET "i486p"]
[BITS 32]
ORG	0

		ALIGNB	16
my_add:						; int my_add(int a, int b)
		MOV		EAX,[ESP+4]
		MOV		EDX,[ESP+8]
		ADD		EAX,EDX
		RET

		ALIGNB	16
my_mul:						; int my_mul(int a, int b)
		MOV		EAX,[ESP+4]
		MOV		EDX,[ESP+8]
		IMUL	EAX,EDX
		RET

		ALIGNB	16
my_strlen:					; int my_strlen(char *s)
		MOV		ECX,[ESP+4]
		XOR		EAX,EAX
sl_loop:
		CMP		BYTE [ECX+EAX],0
		JE		sl_done
		INC		EAX
		JMP		sl_loop
sl_done:
		RET
