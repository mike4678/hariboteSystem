[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api035.nas"]

		GLOBAL	_api_dwm_getcmd

[SECTION .text]

_api_dwm_getcmd:	; int api_dwm_getcmd(char *dst, int max);
		PUSH	EBX
		PUSH	ECX
		MOV		EDX,35
		MOV		EBX,[ESP+12]		; dst
		MOV		ECX,[ESP+16]		; max
		INT		0x40
		POP		ECX
		POP		EBX
		RET
