[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api037.nas"]

		GLOBAL	_api_dwm_done

[SECTION .text]

_api_dwm_done:		; int api_dwm_done(void);
		MOV		EDX,37
		INT		0x40
		RET
