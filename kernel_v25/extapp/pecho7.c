#include "ce_app.h"

/* posix-1206 fixture: child that exits with a non-zero status (7).  The
 * kernel waitpid must report the exact code 7 back to the parent. */
__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    (void)argc; (void)argv;
    catos_api_t *api = CE_API();
    api->write("pecho7: child exiting 7\n");
    return 7;
}
