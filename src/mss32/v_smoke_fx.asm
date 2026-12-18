; FX scheduler, CoD2 MP 1.3. Return zero for a replaced smoke grenade.
; Other effects continue at the instruction after the saved prologue.
bits 32
section .text
extern _v_smoke_effect
global _v_smoke_scheduleFx
_v_smoke_scheduleFx:
    pushfd
    pushad
    lea eax, [esp + 36]
    push dword [eax + 8]
    push dword [eax + 4]
    call _v_smoke_effect
    add esp, 8
    test eax, eax
    jnz .replaced
    popad
    popfd
    sub esp, 0x4c
    mov edx, [0x005d7684]
    push dword 0x00499749
    ret
.replaced:
    popad
    popfd
    xor eax, eax
    ret 16
