; StackCheckStub.nasm - MSVC __chkstk stub
; Provides the symbol so the linker resolves variadic/large-frame references.
; Returns immediately without probing (safe for small UEFI stack environments).

    SECTION .text

global __chkstk
__chkstk:
    ret
