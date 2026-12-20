[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api030.nas"]

		GLOBAL	_api_mouse_btn

[SECTION .text]

_api_mouse_btn:		; int api_mouse_btn(void);  位 0=左键 1=右键 2=中键
		MOV		EDX,30
		INT		0x40
		RET
