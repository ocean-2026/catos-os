/* case: gptrarray_grow.c
 * category: glib_lite
 * feature: GPtrArray 多次增长与遍历取值
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    GPtrArray *a;
    int i;

    a = g_ptr_array_new();
    for (i = 0; i < 7; i++) g_ptr_array_add(a, (void *)(i + 1));

    if (a->len != 7) return 51;
    if (a->pdata[0] != (void *)1) return 52;
    if (a->pdata[6] != (void *)7) return 53;

    g_ptr_array_free(a, 1);
    return 42;
}
