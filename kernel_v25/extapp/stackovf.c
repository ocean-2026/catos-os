#include "ce_abi.h"

catos_api_t *__ce_api __attribute__((section(".ce_api"))) = (catos_api_t *)0;

/* stackovf.ce - prove the user stack guard page is diagnosed, not silent.
 *
 * The user stack is 128 KiB; the page directly below it is deliberately
 * absent (USER_STACK_GUARD).  This program recurses with a real local
 * buffer until the frame pointer steps into that page.  Expected serial:
 *   [stack] STACK OVERFLOW cr2=0x...
 *   [task N 'stackovf.ce' killed: STACK OVERFLOW ...]
 * and the shell must survive.
 */
__attribute__((noinline))
static int dive(catos_api_t *api, int depth) {
    volatile unsigned char buf[192];
    buf[0] = (unsigned char)depth;
    buf[191] = (unsigned char)(depth ^ 0x5A);
    if ((depth & 63) == 0) api->write(".");
    /* The post-call use of buf keeps this a real frame (no tail call). */
    return dive(api, depth + 1) + buf[0] + buf[191];
}

__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    catos_api_t *api = CE_API();
    (void)argc; (void)argv;
    api->write("[stackovf] recursing until the guard page...\n");
    int r = dive(api, 0);
    api->write("[stackovf] NOT REACHED (depth returned)\n");
    return r & 0x7F;
}
