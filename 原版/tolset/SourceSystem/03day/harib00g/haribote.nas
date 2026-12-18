; haribote-os
; TAB=4

		ORG		0xc200			; このプログラムがどこに読み込まれるのか

		MOV		BH,0			; VGAグラフィックス、320x200x8bitカラー
		MOV		AH,0x0E
		MOV		AL,"Starting｡｣｡｣"
		MOV     BL｣ｬ10
		INT		0x10
fin:
		HLT
		JMP		fin
