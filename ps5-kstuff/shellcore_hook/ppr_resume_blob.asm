BITS 64

SECTION .rodata align=16
GLOBAL ppr_resume_blob_start
GLOBAL ppr_resume_blob_end

ppr_resume_blob_start:
    INCBIN "ppr_resume.bin"
ppr_resume_blob_end:

SECTION .note.GNU-stack noalloc noexec nowrite progbits
