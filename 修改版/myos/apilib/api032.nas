[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api032.nas"]

		GLOBAL	_api_getmsg

[SECTION .text]

_api_getmsg:		; int api_getmsg(void);
		MOV		EDX,32
		INT		0x40
		RET
