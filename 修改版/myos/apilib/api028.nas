[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api028.nas"]

		GLOBAL	_api_mouse_x

[SECTION .text]

_api_mouse_x:		; int api_mouse_x(void);
		MOV		EDX,28
		INT		0x40
		RET
