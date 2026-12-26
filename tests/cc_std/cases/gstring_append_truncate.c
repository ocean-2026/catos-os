/* case: gstring_append_truncate.c
 * category: glib_lite
 * feature: GString append/append_c/append_len 拼接与 truncate 截断
 * exit: 42
 */
#include <glib.h>
#include <string.h>

int ce_main(int argc, char **argv) {
    GString *s;

    s = g_string_new("hello");
    g_string_append(s, " world");
    g_string_append_c(s, '!');
    g_string_append_len(s, "xyz", 1);

    /* hello(5) + " world"(6) + !(1) + x(1) = 13 */
    if (s->len != 13) return 41;

    g_string_truncate(s, 5);
    if (s->len != 5) return 42;
    if (strcmp(s->str, "hello") != 0) return 43;

    g_string_free(s, 1);
    return 42;
}
