/* case: gerror_propagate.c
 * category: glib_lite
 * feature: GError 二次 g_set_error 覆盖与 free 释放
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    GError *e = 0;

    g_set_error(&e, 1, 7, "first");
    if (e == 0 || e->code != 7) return 81;

    g_set_error(&e, 2, 9, "second");
    if (e == 0 || e->code != 9) return 82;

    g_error_free(e);
    return 42;
}
