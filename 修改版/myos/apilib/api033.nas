[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api033.nas"]

		GLOBAL	_api_dwm_attach

[SECTION .text]

_api_dwm_attach:	; int api_dwm_attach(int heap_off, int heap_size);
		PUSH	EBX
		PUSH	ECX
		MOV		EDX,33
		MOV		EBX,[ESP+12]		; heap_off
		MOV		ECX,[ESP+16]		; heap_size
		INT		0x40
		POP		ECX
		POP		EBX
		RET
