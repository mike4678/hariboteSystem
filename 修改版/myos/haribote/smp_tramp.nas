; smp_tramp.nas : 32-bit SMP AP trampoline (binary blob, copied to 0x00007000 by smp.c)
;  - AP starts in real mode at CS=0x0700,IP=0 (SIPI vector 0x07)
;  - switch to protected mode with a temporary GDT built by smp.c at 0x00007E00
;  - far jump into kernel code selector 0x10 (base 0x280000) at param EIP
;  Parameter block (filled by smp.c, absolute physical addresses):
;    0x006EF0 : u32 kernel eip
;    0x006EF4 : u16 kernel cs (0x0010)
;    0x006F04 : u32 stack top
;    0x006F08 : u32 cpu index
;    0x006F0C : u32 apic id
;    0x006F30 : gdtr (u16 limit + u32 base = 0x6E00)
;  Diag slots (dumped with the QEMU monitor at 0xA000):
;    0xA020 = 0xA1 real entry / 0xA024 = 0xA2 protected / 0xA028 = 0xA3 C entry
;  Temporary GDT layout (0x6E00):
;    0x08 flat data 4GB / 0x10 kernel code (base 0x280000) / 0x18 flat code 4GB
;  ASCII only. TAB=4

[INSTRSET "i486p"]
[BITS 16]
ORG 0x7000

smp_trampoline_entry:
	MOV		DWORD [0xA020],0xA1
	CLI
	XOR		AX,AX
	MOV		DS,AX
	MOV		ES,AX
	MOV		SS,AX
	MOV		SP,0x6C00

	; fast A20 gate (already open on BSP path, harmless here)
	IN		AL,0x92
	OR		AL,2
	OUT		0x92,AL

	; temporary GDT
	LGDT	[0x6F30]

	; protected mode
	MOV		EAX,CR0
	OR		EAX,1
	MOV		CR0,EAX
	JMP		DWORD 0x18:smp_pm32

[BITS 32]
smp_pm32:
	MOV		DWORD [0xA024],0xA2
	MOV		AX,0x08
	MOV		DS,AX
	MOV		ES,AX
	MOV		FS,AX
	MOV		GS,AX
	MOV		SS,AX
	MOV		ESP,[0x6F04]

	; enter kernel code segment (0x10, base 0x280000) at the C entry
	PUSH	DWORD 0x10
	PUSH	DWORD [0x6EF0]
	RETF

	RESB	0x8000-$
