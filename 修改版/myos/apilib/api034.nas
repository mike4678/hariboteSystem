[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api034.nas"]

		GLOBAL	_api_dwm_wait

[SECTION .text]

_api_dwm_wait:		; int api_dwm_wait(int ms);
		PUSH	EBX
		MOV		EDX,34
		MOV		EBX,[ESP+8]			; ms
		INT		0x40
		POP		EBX
		RET
