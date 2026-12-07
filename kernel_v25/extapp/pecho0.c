#include "ce_app.h"

/* posix-1206 fixture: child that exits 0.  The kernel waitpid must report a
 * normal exit with status 0. */
__attribute__((section(".text.ce_entry")))
int ce_main(int argc, char **argv) {
    (void)argc; (void)argv;
    catos_api_t *api = CE_API();
    api->write("pecho0: child exiting 0\n");
    return 0;
}
