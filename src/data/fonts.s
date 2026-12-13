# Embedded UI fonts: Geist Mono (SIL Open Font License 1.1 - see assets/fonts/OFL.txt).
# The bytes are incbin'd so the client DLL carries the fonts and needs no runtime file.
.section .rdata,"dr"

.balign 16
.globl starline_font_geist_mono_regular
starline_font_geist_mono_regular:
.incbin "assets/fonts/GeistMono-Regular.ttf"
.globl starline_font_geist_mono_regular_end
starline_font_geist_mono_regular_end:

.balign 16
.globl starline_font_geist_mono_bold
starline_font_geist_mono_bold:
.incbin "assets/fonts/GeistMono-Bold.ttf"
.globl starline_font_geist_mono_bold_end
starline_font_geist_mono_bold_end:
