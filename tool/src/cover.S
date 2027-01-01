/* Cover pictures for the window. A game without one gets a plain card. */
.section .rdata,"dr"
.globl fc_cover_begin
.globl fc_cover_end
.balign 16
fc_cover_begin:
#ifdef FC_COVER
.incbin FC_COVER
#endif
fc_cover_end:
.globl sc_cover_begin
.globl sc_cover_end
.balign 16
sc_cover_begin:
#ifdef SC_COVER
.incbin SC_COVER
#endif
sc_cover_end:
.byte 0
