[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api036.nas"]

		GLOBAL	_api_dwm_present

[SECTION .text]

_api_dwm_present:	; int api_dwm_present(char *src, int x, int y, int w, int h);
		PUSH	EDI
		PUSH	ESI
		PUSH	ECX
		PUSH	EBX
		MOV		EDX,36
		MOV		EBX,[ESP+20]		; src
		MOV		ESI,[ESP+24]		; x
		MOV		EDI,[ESP+28]		; y
		MOV		EAX,[ESP+32]		; w
		MOV		ECX,[ESP+36]		; h
		INT		0x40
		POP		EBX
		POP		ECX
		POP		ESI
		POP		EDI
		RET
