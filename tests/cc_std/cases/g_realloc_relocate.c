/* case: g_realloc_relocate.c
 * category: glib_lite
 * feature: g_realloc 搬迁后旧块内容保留（旧指针释放后失效）
 * exit: 0
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    char *p;

    p = (char *)g_malloc(8);
    p[0] = 'a'; p[1] = 0;
    p = (char *)g_realloc(p, 16);
    if (p[0] != 'a') return 61;

    g_free(p);
    return 0;
}
