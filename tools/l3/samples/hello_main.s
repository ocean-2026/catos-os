; ============================================================================
; hello_main.s -- M4-3 multi-module probe: entry module.
;
; Calls an exported function in hello_lib.s; the API table slot and the
; message string live in the lib module.  Cross-module references are
; resolved by ldce.
; ============================================================================

global entry
extern libfunc
extern api_slot

entry:
    mov ebx, [api_slot]        ; ebx = catos_api table pointer
    call libfunc
    xor eax, eax
    ret
