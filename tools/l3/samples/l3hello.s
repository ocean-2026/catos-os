; ============================================================================
; l3hello.s -- L3 MVP guest probe, assembled by our own as386, packed by
; packce into a CE01 flat image (/bin/l3hello.ce).  This is the first L3
; "system-produced" guest binary on the CatOS v25 carrier.
;
; CE01 load contract (kernel_v25/src/task.c, ce_load_into):
;   * image loaded at USER_IMAGE_BASE 0x2000000 (CE_LOAD_BASE);
;   * entry point = image offset 0 (header entry field must be 0);
;   * the 4-byte API slot inside the image is patched with VS_TABLE before
;     entry; the program reads that slot to get the catos_api table pointer;
;   * cdecl: arguments pushed on the stack, caller cleans; a plain `ret`
;     returns to the kernel exit trampoline installed on the entry stack.
;
; API table slots (include/ce.h / ce_abi.h):
;   0 write(const char *s)   1 putc   2 cls   3 readline   4 time_str ...
; ============================================================================

entry:
    mov eax, [api_slot]        ; eax = catos_api table pointer (VS_TABLE)
    push msg1
    call [eax]                 ; api->write(msg1)  (slot 0)
    add esp, 4
    push msg2
    call [eax]
    add esp, 4
    push msg3
    call [eax]
    add esp, 4
    ret

msg1: db "L3 bootstrap prototype OK", 10, 0
msg2: db "as386 + packce produced this CE01 flat image", 10, 0
msg3: db "loaded by CatOS task_spawn_ce", 10, 0
api_slot: dd 0
