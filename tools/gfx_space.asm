; Reserves the game's addresses inside gfx_oracle.exe. The exe is linked at
; base 0x10000 and ".text$00" sorts to the start of its code section, so this
; block begins at 0x11000 before Windows can place anything else there.
.386
.model flat
OPTION DOTNAME

.text$00 SEGMENT PARA PUBLIC 'CODE'
PUBLIC _game_space
_game_space DB 200000h DUP (0)
.text$00 ENDS
END
