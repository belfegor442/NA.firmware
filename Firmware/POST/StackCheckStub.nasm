; StackCheckStub.nasm - Stack check stubs for UEFI
; Provides symbols so the linker resolves variadic/large-frame references.
; Returns immediately without probing (safe for small UEFI stack environments).

    SECTION .text

; MSVC __chkstk
global __chkstk
__chkstk:
    ret

; MinGW ___chkstk_ms
global ___chkstk_ms
___chkstk_ms:
    ret
