[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api031.nas"]

		GLOBAL	_api_fwrite

[SECTION .text]

_api_fwrite:		; int api_fwrite(char *fname, char *buf, int size);
		PUSH	EBX
		MOV		EDX,31
		MOV		EBX,[ESP+8]		; fname
		MOV		EAX,[ESP+12]	; buf
		MOV		ECX,[ESP+16]	; size
		INT		0x40
		POP		EBX
		RET
