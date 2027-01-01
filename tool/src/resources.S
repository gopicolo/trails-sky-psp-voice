/* Project data compiled into the program. Paths come from CMake. */
#if defined(__ELF__)
.section .rodata
#else
.section .rdata,"dr"
#endif
.macro embed name, file
.globl \name\()_begin
.globl \name\()_end
.balign 16
\name\()_begin:
.incbin "\file"
\name\()_end:
.byte 0
.endm
embed fc_lines, FC_LINES
embed fc_battle, FC_BATTLE
embed fc_eboot, FC_EBOOT
embed fc_terms, FC_TERMS
embed sc_lines, SC_LINES
embed sc_battle, SC_BATTLE
embed sc_eboot, SC_EBOOT
embed sc_terms, SC_TERMS
embed third_lines, THIRD_LINES
embed third_eboot, THIRD_EBOOT
#if defined(__ELF__)
.section .note.GNU-stack,"",%progbits
#endif
