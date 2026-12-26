/* case: glist_chain.c
 * category: glib_lite
 * feature: GList append/prepend 链表与 find 查找
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    GList *l;

    l = g_list_append(0, (void *)1);
    l = g_list_append(l, (void *)2);
    l = g_list_prepend(l, (void *)3);

    if (g_list_find(l, (void *)2) != (void *)2) return 61;
    if (g_list_find(l, (void *)9) != 0) return 62;

    g_list_free(l);
    return 42;
}
