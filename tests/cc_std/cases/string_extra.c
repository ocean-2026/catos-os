/* case: string_extra.c
 * category: cc_std
 * feature: memchr/memrchr/strnlen/strspn/strcspn/strcasecmp/strtok_r
 * exit: 42
 */
#include <string.h>

int ce_main(int argc, char **argv) {
    char data[16];
    char *sp;
    char *tok;
    char *p;

    strcpy(data, "abcdef");
    p = memchr(data, 'd', 6);
    if (p == 0 || p[0] != 'd') return 31;

    p = memrchr(data, 'b', 6);
    if (p == 0 || p[0] != 'b') return 32;

    if (strnlen(data, 10) != 6) return 33;
    if (strspn("aabx", "ab") != 3) return 34;
    if (strcspn("aabx", "bx") != 2) return 35;
    if (strcasecmp("AbC", "aBc") != 0) return 36;

    strcpy(data, "one,two,three");
    tok = strtok_r(data, ",", &sp);
    if (tok == 0 || tok[0] != 'o') return 37;
    tok = strtok_r(0, ",", &sp);
    if (tok == 0 || tok[0] != 't') return 38;

    return 42;
}
