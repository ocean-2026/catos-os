/* case: ghashtable_grow_shrink.c
 * category: glib_lite
 * feature: GHashTable 超水位扩容、删除后水位收缩，条目重定位后仍可查
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    GHashTable *h;
    char buf[16];
    int i;

    h = g_hash_table_new();
    for (i = 0; i < 20; i++) {
        g_snprintf(buf, 16, "k%d", i);
        g_hash_table_insert(h, buf, (void *)(i + 1));
    }
    for (i = 0; i < 20; i++) {
        g_snprintf(buf, 16, "k%d", i);
        if ((int)g_hash_table_lookup(h, buf) != i + 1) return 61;
    }
    for (i = 0; i < 17; i++) {
        g_snprintf(buf, 16, "k%d", i);
        g_hash_table_remove(h, buf);
    }
    for (i = 0; i < 17; i++) {
        g_snprintf(buf, 16, "k%d", i);
        if (g_hash_table_lookup(h, buf) != 0) return 62;
    }
    g_snprintf(buf, 16, "k19");
    if ((int)g_hash_table_lookup(h, buf) != 20) return 63;

    g_hash_table_destroy(h);
    return 42;
}
