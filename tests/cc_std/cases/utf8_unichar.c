/* case: utf8_unichar.c
 * category: glib_lite
 * feature: g_unichar_type ASCII 分类与 g_utf8_strlen/char_len 边界
 * exit: 42
 */
#include <glib.h>

int ce_main(int argc, char **argv) {
    /* category numbers per GLib GUnicodeType: 5 upper, 4 lower, 9 digit,
     * 12 space, 29 other symbol (glib.h header note). */
    if (g_unichar_type('Z') != 5) return 91;
    if (g_unichar_type('z') != 4) return 92;
    if (g_unichar_type('7') != 9) return 93;
    if (g_unichar_type(' ') != 12) return 94;
    if (g_unichar_type('!') != 29) return 95;

    if (g_utf8_strlen("abc") != 3) return 96;
    if (g_utf8_char_len("abc") != 1) return 97;

    return 42;
}
