; naskfunc
; TAB=4

[FORMAT "WCOFF"]				; �I�u�W�F�N�g�t�@�C������郂�[�h	
[INSTRSET "i486p"]				; 486�̖��߂܂Ŏg�������Ƃ����L�q
[BITS 32]						; 32�r�b�g���[�h�p�̋@�B�����点��
[FILE "naskfunc.nas"]			; �\�[�X�t�@�C�������

		GLOBAL	_io_hlt, _io_cli, _io_sti, _io_stihlt
		GLOBAL	_cpu_id32, _cpu_id32_sub
		GLOBAL	_io_in8,  _io_in16,  _io_in32
		GLOBAL	_io_out8, _io_out16, _io_out32
		GLOBAL	_io_insw, _io_outsw
		GLOBAL	_io_load_eflags, _io_store_eflags
		GLOBAL	_load_gdtr, _load_idtr
		GLOBAL	_load_cr0, _store_cr0, _load_cr2, _load_cr3, _store_cr3, _load_cr4, _store_cr4, _asm_paging_on
		GLOBAL	_load_tr
		GLOBAL	_asm_inthandler20, _asm_inthandler21
		GLOBAL	_asm_inthandler2c, _asm_inthandler0c
		GLOBAL	_asm_inthandler0d, _asm_end_app
	GLOBAL	_asm_exc00, _asm_exc03, _asm_exc06, _asm_exc07, _asm_exc09
	GLOBAL	_asm_exc08, _asm_exc0a, _asm_exc0b, _asm_exc0e
		GLOBAL	_memtest_sub
		GLOBAL	_farjmp, _farcall
	GLOBAL	_pe_call_dllmain
	GLOBAL	_asm_inthandler80, _asm_inthandler81, _asm_inthandler82, _asm_inthandler83, _asm_inthandler_ff
	GLOBAL	_xchg32, _smp_invlpg, _smp_tsc, _smp_ctx_switch, _smp_cpuid, _asm_fpu_enable, _asm_fxsave, _asm_fxrstor, _asm_fpu_getcw, _asm_fpu_setcw
		GLOBAL	_asm_hrb_api, _start_app
		EXTERN	_inthandler20, _inthandler21
		EXTERN	_inthandler2c, _inthandler0d
		EXTERN	_inthandler0c
		EXTERN	_hrb_api
	EXTERN	_exc_nocode00, _exc_nocode03, _exc_nocode06, _exc_nocode07, _exc_nocode09
	EXTERN	_exc_code08, _exc_code0a, _exc_code0b, _exc_code0e
	EXTERN	_smp_ipi_handler

[SECTION .text]

_io_hlt:	; void io_hlt(void);
		HLT
		RET

_io_cli:	; void io_cli(void);
		CLI
		RET

_io_sti:	; void io_sti(void);
		STI
		RET

_io_stihlt:	; void io_stihlt(void);
		STI
		HLT
		RET

_io_in8:	; int io_in8(int port);
		MOV		EDX,[ESP+4]		; port
		MOV		EAX,0
		IN		AL,DX
		RET

_io_in16:	; int io_in16(int port);
		MOV		EDX,[ESP+4]		; port
		MOV		EAX,0
		IN		AX,DX
		RET

_io_in32:	; int io_in32(int port);
		MOV		EDX,[ESP+4]		; port
		IN		EAX,DX
		RET

_io_out8:	; void io_out8(int port, int data);
		MOV		EDX,[ESP+4]		; port
		MOV		AL,[ESP+8]		; data
		OUT		DX,AL
		RET

_io_out16:	; void io_out16(int port, int data);
		MOV		EDX,[ESP+4]		; port
		MOV		EAX,[ESP+8]		; data
		OUT		DX,AX
		RET

_io_out32:	; void io_out32(int port, int data);
		MOV		EDX,[ESP+4]		; port
		MOV		EAX,[ESP+8]		; data
		OUT		DX,EAX
		RET

_io_insw:	; void io_insw(int port, void *addr, int count);
		PUSH	EDI
		MOV		EDX,[ESP+8]		; port
		MOV		EDI,[ESP+12]	; addr
		MOV		ECX,[ESP+16]	; count
insw_loop:
		IN		AX,DX
		MOV		[EDI],AX
		ADD		EDI,2
		SUB		ECX,1
		JNZ		insw_loop
		POP		EDI
		RET

_io_outsw:	; void io_outsw(int port, void *addr, int count);
		PUSH	ESI
		MOV		EDX,[ESP+8]		; port
		MOV		ESI,[ESP+12]	; addr
		MOV		ECX,[ESP+16]	; count
outsw_loop:
		MOV		AX,[ESI]
		OUT		DX,AX
		ADD		ESI,2
		SUB		ECX,1
		JNZ		outsw_loop
		POP		ESI
		RET

_io_load_eflags:	; int io_load_eflags(void);
		PUSHFD		; PUSH EFLAGS という意味
		POP		EAX
		RET

_io_store_eflags:	; void io_store_eflags(int eflags);
		MOV		EAX,[ESP+4]
		PUSH	EAX
		POPFD		; POP EFLAGS �Ƃ����Ӗ�
		RET

_load_gdtr:		; void load_gdtr(int limit, int addr);
		MOV		AX,[ESP+4]		; limit
		MOV		[ESP+6],AX
		LGDT	[ESP+6]
		RET

_load_idtr:		; void load_idtr(int limit, int addr);
		MOV		AX,[ESP+4]		; limit
		MOV		[ESP+6],AX
		LIDT	[ESP+6]
		RET

_load_cr0:		; int load_cr0(void);
		MOV		EAX,CR0
		RET

_store_cr0:		; void store_cr0(int cr0);
		MOV		EAX,[ESP+4]
		MOV		CR0,EAX
		RET

_load_cr2:		; int load_cr2(void);
		MOV		EAX,CR2
		RET

_load_cr3:		; int load_cr3(void);
		MOV		EAX,CR3
		RET

_store_cr3:		; void store_cr3(int cr3);
		MOV		EAX,[ESP+4]
		MOV		CR3,EAX
		RET

_load_cr4:		; int load_cr4(void);
		MOV		EAX,CR4
		RET

_store_cr4:		; void store_cr4(int cr4);
		MOV		EAX,[ESP+4]
		MOV		CR4,EAX
		RET

; void asm_paging_on(int cr3);
; CR4.PSE (4 MB pages) + CR0.PG|CR0.WP, with the identity map already built
_asm_paging_on:
		MOV		EAX,[ESP+4]
		MOV		CR3,EAX
		MOV		EAX,CR4
		OR		EAX,0x00000010		; PSE
		MOV		CR4,EAX
		MOV		EAX,CR0
		OR		EAX,0x80010000		; PG | WP
		MOV		CR0,EAX
		RET

_load_tr:		; void load_tr(int tr);
		LTR		[ESP+4]			; tr
		RET

_asm_inthandler20:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AL,0x60
		OUT		0x0020,AL		; 提前 EOI：C 侧再发一次也无害，避免 PIC 卡在服务状态
		MOV		EAX,ESP
		PUSH	EAX
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		CALL	_inthandler20
		POP		EAX
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler21:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AL,0x61
		OUT		0x0020,AL		; 提前 EOI（键盘 IRQ1）
		MOV		EAX,ESP
		PUSH	EAX
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		CALL	_inthandler21
		POP		EAX
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler2c:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		EAX,ESP
		PUSH	EAX
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		CALL	_inthandler2c
		POP		EAX
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler0c:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		EAX,ESP
		PUSH	EAX
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		CALL	_inthandler0c
		CMP		EAX,0
		JNE		_asm_end_app
		POP		EAX
		POPAD
		POP		DS
		POP		ES
		ADD		ESP,4			; INT 0x0c �ł��A���ꂪ�K�v
		IRETD

_asm_inthandler0d:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		EAX,ESP
		PUSH	EAX
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		CALL	_inthandler0d
		CMP		EAX,0			; ���������Ⴄ
		JNE		_asm_end_app	; ���������Ⴄ
		POP		EAX
		POPAD
		POP		DS
		POP		ES
		ADD		ESP,4			; INT 0x0d �ł́A���ꂪ�K�v
		IRETD

_asm_exc00:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_nocode00
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		IRETD

_asm_exc03:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_nocode03
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		IRETD

_asm_exc06:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_nocode06
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		IRETD

_asm_exc07:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_nocode07
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		IRETD

_asm_exc09:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_nocode09
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		IRETD

_asm_exc08:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_code08
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		ADD	ESP,4			; skip pushed error code
		IRETD

_asm_exc0a:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_code0a
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		ADD	ESP,4			; skip pushed error code
		IRETD

_asm_exc0b:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_code0b
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		ADD	ESP,4			; skip pushed error code
		IRETD

_asm_exc0e:
		STI
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV	EAX,ESP
		PUSH	EAX
		MOV	AX,SS
		MOV	DS,AX
		MOV	ES,AX
		CALL	_exc_code0e
		CMP	EAX,0
		JNE	_asm_end_app
		POP	EAX
		POPAD
		POP	DS
		POP	ES
		ADD	ESP,4			; skip pushed error code
		IRETD

_memtest_sub:	; unsigned int memtest_sub(unsigned int start, unsigned int end)
		PUSH	EDI						; �iEBX, ESI, EDI ���g�������̂Łj
		PUSH	ESI
		PUSH	EBX
		MOV		ESI,0xaa55aa55			; pat0 = 0xaa55aa55;
		MOV		EDI,0x55aa55aa			; pat1 = 0x55aa55aa;
		MOV		EAX,[ESP+12+4]			; i = start;
mts_loop:
		MOV		EBX,EAX
		ADD		EBX,0xffc				; p = i + 0xffc;
		MOV		EDX,[EBX]				; old = *p;
		MOV		[EBX],ESI				; *p = pat0;
		XOR		DWORD [EBX],0xffffffff	; *p ^= 0xffffffff;
		CMP		EDI,[EBX]				; if (*p != pat1) goto fin;
		JNE		mts_fin
		XOR		DWORD [EBX],0xffffffff	; *p ^= 0xffffffff;
		CMP		ESI,[EBX]				; if (*p != pat0) goto fin;
		JNE		mts_fin
		MOV		[EBX],EDX				; *p = old;
		ADD		EAX,0x1000				; i += 0x1000;
		CMP		EAX,[ESP+12+8]			; if (i <= end) goto mts_loop;
		JBE		mts_loop
		POP		EBX
		POP		ESI
		POP		EDI
		RET
mts_fin:
		MOV		[EBX],EDX				; *p = old;
		POP		EBX
		POP		ESI
		POP		EDI
		RET

_farjmp:		; void farjmp(int eip, int cs);
		JMP		FAR	[ESP+4]				; eip, cs
		RET

_farcall:		; void farcall(int eip, int cs);
		CALL	FAR	[ESP+4]				; eip, cs
		RET

_asm_hrb_api:
		STI
		PUSH	DS
		PUSH	ES
		PUSHAD		; �ۑ��̂��߂�PUSH
		PUSHAD		; hrb_api�ɂ킽�����߂�PUSH
		MOV		AX,SS
		MOV		DS,AX		; OS�p�̃Z�O�����g��DS��ES�ɂ������
		MOV		ES,AX
		CALL	_hrb_api
		CMP		EAX,0		; EAX��0�łȂ���΃A�v���I������
		JNE		_asm_end_app
		ADD		ESP,32
		POPAD
		POP		ES
		POP		DS
		IRETD
_asm_end_app:
;	EAX��tss.esp0�̔Ԓn
		MOV		ESP,[EAX]
		MOV		DWORD [EAX+4],0
		POPAD
		RET					; cmd_app�֋A��

_start_app:		; void start_app(int eip, int cs, int esp, int ds, int *tss_esp0);
		PUSHAD		; 32�r�b�g���W�X�^��S���ۑ����Ă���
		MOV		EAX,[ESP+36]	; �A�v���p��EIP
		MOV		ECX,[ESP+40]	; �A�v���p��CS
		MOV		EDX,[ESP+44]	; �A�v���p��ESP
		MOV		EBX,[ESP+48]	; �A�v���p��DS/SS
		MOV		EBP,[ESP+52]	; tss.esp0�̔Ԓn
		MOV		[EBP  ],ESP		; OS�p��ESP��ۑ�
		MOV		[EBP+4],SS		; OS�p��SS��ۑ�
		MOV		ES,BX
		MOV		DS,BX
		MOV		FS,BX
		MOV		GS,BX
;	�ȉ���RETF�ŃA�v���ɍs�����邽�߂̃X�^�b�N����
		OR		ECX,3			; �A�v���p�̃Z�O�����g�ԍ���3��OR����
		OR		EBX,3			; �A�v���p�̃Z�O�����g�ԍ���3��OR����
		PUSH	EBX				; �A�v����SS
		PUSH	EDX				; �A�v����ESP
		PUSH	ECX				; �A�v����CS
		PUSH	EAX				; �A�v����EIP
		RETF
;	�A�v�����I�����Ă������ɂ͗��Ȃ�

; cpu_id32 : void cpu_id32(unsigned int leaf, unsigned int *out)
_cpu_id32:
		PUSH	EBP
		MOV		EBP,ESP
		PUSH	EBX
		PUSH	EDI
		MOV		EAX,[EBP+8]
		MOV		EDI,[EBP+12]
		MOV		ECX,0
		DB		0x0F,0xA2
		MOV		[EDI],EAX
		MOV		[EDI+4],EBX
		MOV		[EDI+8],ECX
		MOV		[EDI+12],EDX
		POP		EDI
		POP		EBX
		POP		EBP
		RET

; cpu_id32_sub : void cpu_id32_sub(unsigned int leaf, unsigned int sub, unsigned int *out)
_cpu_id32_sub:
		PUSH	EBP
		MOV		EBP,ESP
		PUSH	EBX
		PUSH	EDI
		MOV		EAX,[EBP+8]
		MOV		ECX,[EBP+12]
		MOV		EDI,[EBP+16]
		DB		0x0F,0xA2
		MOV		[EDI],EAX
		MOV		[EDI+4],EBX
		MOV		[EDI+8],ECX
		MOV		[EDI+12],EDX
		POP		EDI
		POP		EBX
		POP		EBP
		RET
		GLOBAL	_rdtsc32
_rdtsc32:		; unsigned int rdtsc32(void), EDX:EAX = tsc
		DB		0x0f, 0x31
		RET

; int pe_call_dllmain(entry, hinst, reason, reserved); stdcall via callee ret 0xC
_pe_call_dllmain:
		PUSH	EBX
		PUSH	ESI
		MOV		EBX,[ESP+0x0C]	; entry
		MOV		EAX,[ESP+0x10]	; hinst
		MOV		ECX,[ESP+0x14]	; reason
		MOV		EDX,[ESP+0x18]	; reserved
		PUSH	EDX
		PUSH	ECX
		PUSH	EAX
		CALL	EBX
		POP		ESI
		POP		EBX
		RET

; ---- 32-bit SMP: IPI vector handlers (0x80 resched / 0x81 tlb shootdown) ----
_asm_inthandler80:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		PUSH	DWORD 0x80
		CALL	_smp_ipi_handler
		ADD		ESP,4
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler81:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		PUSH	DWORD 0x81
		CALL	_smp_ipi_handler
		ADD		ESP,4
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler82:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		PUSH	DWORD 0x82
		CALL	_smp_ipi_handler
		ADD		ESP,4
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler83:
		PUSH	ES
		PUSH	DS
		PUSHAD
		MOV		AX,SS
		MOV		DS,AX
		MOV		ES,AX
		PUSH	DWORD 0x83
		CALL	_smp_ipi_handler
		ADD		ESP,4
		POPAD
		POP		DS
		POP		ES
		IRETD

_asm_inthandler_ff:
		IRETD

_xchg32:	; int xchg32(int *ptr, int val)
		MOV		EDX,[ESP+4]
		MOV		EAX,[ESP+8]
		XCHG	EAX,[EDX]
		RET

_smp_invlpg:	; void smp_invlpg(unsigned int vaddr)
		MOV		EAX,[ESP+4]
		INVLPG	[EAX]
		RET

_smp_tsc:	; unsigned int smp_tsc(void)  (low 32 bits of the cycle counter)
		RDTSC
		RET

_smp_cpuid:	; void smp_cpuid(int leaf, int sub, unsigned int *out)
		PUSH	EBP
		MOV		EBP,ESP
		PUSH	EBX
		PUSH	ESI
		MOV		ESI,[EBP+16]		; out
		MOV		EAX,[EBP+8]		; leaf
		MOV		ECX,[EBP+12]		; subleaf
		DB		0x0f,0xa2		; CPUID (raw bytes for gas2nask)
		MOV		[ESI],EAX
		MOV		[ESI+4],EBX
		MOV		[ESI+8],ECX
		MOV		[ESI+12],EDX
		POP		ESI
		POP		EBX
		POP		EBP
		RET

_smp_ctx_switch:	; void smp_ctx_switch(unsigned int *save_esp, unsigned int load_esp)
		MOV		EAX,[ESP+4]
		MOV		EDX,[ESP+8]
		PUSH	EBP
		PUSH	EBX
		PUSH	ESI
		PUSH	EDI
		MOV		[EAX],ESP
		MOV		ESP,EDX
		POP		EDI
		POP		ESI
		POP		EBX
		POP		EBP
		RET

; ---- fpu / sse state (pre-ring3 requirement) -------------------------

_asm_fpu_enable:	; unsigned int asm_fpu_enable(void)
		DB		0x0f,0x20,0xc0		; mov eax,cr0
		MOV		EDX,EAX
		AND		EAX,0xfffffff3		; clear EM(2) and TS(3)
		OR		EAX,0x22			; set MP(1) and NE(5)
		DB		0x0f,0x22,0xc0		; mov cr0,eax
		DB		0x0f,0x20,0xe0		; mov eax,cr4
		OR		EAX,0x600			; OSFXSR(9), OSXMMEXCPT(10)
		DB		0x0f,0x22,0xe0		; mov cr4,eax
		DB		0xdb,0xe3			; fninit
		MOV		EAX,EDX
		RET

_asm_fxsave:	; void asm_fxsave(void *p)
		MOV		EAX,[ESP+4]
		DB		0x0f,0xae,0x00		; fxsave [eax]
		RET

_asm_fxrstor:	; void asm_fxrstor(void *p)
		MOV		EAX,[ESP+4]
		DB		0x0f,0xae,0x08		; fxrstor [eax]
		RET

_asm_fpu_getcw:	; unsigned int asm_fpu_getcw(void)
		SUB		ESP,8
		DB		0xd9,0x3c,0x24		; fnstcw [esp]
		MOV		EAX,[ESP]
		ADD		ESP,8
		RET

_asm_fpu_setcw:	; void asm_fpu_setcw(unsigned int w)
		MOV		EAX,[ESP+4]
		SUB		ESP,8
		MOV		[ESP],EAX
		DB		0xd9,0x2c,0x24		; fldcw [esp]
		ADD		ESP,8
		RET
