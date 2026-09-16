;------------------------------------------------------------------------------
; StackCheckStub.nasm
;
; MSVC __chkstk stub for unit tests with large stack frames.
;------------------------------------------------------------------------------

    DEFAULT REL
    SECTION .text

global ASM_PFX(__chkstk)
ASM_PFX(__chkstk):
    ret
