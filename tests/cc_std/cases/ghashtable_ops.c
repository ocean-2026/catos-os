/* case: ghashtable_ops.c
 * category: glib_lite
 * feature: GHashTable 插入/查找/删除（字符串键）
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    GHashTable *h;

    h = g_hash_table_new();
    g_hash_table_insert(h, "name", (void *)100);
    g_hash_table_insert(h, "year", (void *)2026);

    if ((int)g_hash_table_lookup(h, "name") != 100) return 71;
    if ((int)g_hash_table_lookup(h, "year") != 2026) return 72;
    if (g_hash_table_lookup(h, "missing") != 0) return 73;

    g_hash_table_remove(h, "name");
    if (g_hash_table_lookup(h, "name") != 0) return 74;

    g_hash_table_destroy(h);
    return 42;
}
