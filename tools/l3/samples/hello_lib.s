; ============================================================================
; hello_lib.s -- M4-3 multi-module probe: library module.
; Exports libfunc (api->write(hello_str)), hello_str, and api_slot.
; ============================================================================

global libfunc
global hello_str
global api_slot

libfunc:
    push hello_str
    call [ebx]                 ; api->write(msg)  (slot 0)
    add esp, 4
    ret

hello_str: db "multi-module link OK", 10, 0
api_slot: dd 0
