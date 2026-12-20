[FORMAT "WCOFF"]
[INSTRSET "i486p"]
[BITS 32]
[FILE "api038.nas"]

		GLOBAL	_api_dwm_log

[SECTION .text]

_api_dwm_log:		; void api_dwm_log(char *s);
		MOV		EDX,38
		MOV		EBX,[ESP+4]			; s
		INT		0x40
		RET
