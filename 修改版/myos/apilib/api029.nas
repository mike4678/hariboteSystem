[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api029.nas"]

		GLOBAL	_api_mouse_y

[SECTION .text]

_api_mouse_y:		; int api_mouse_y(void);
		MOV		EDX,29
		INT		0x40
		RET
