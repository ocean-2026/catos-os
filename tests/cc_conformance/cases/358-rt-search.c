/* case: 358-rt-search.c
 * category: runtime
 * baseline: PASS
 * feature: freestanding 运行时：strstr/strchr/strrchr/strncmp
 * exit: 42
 */
#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    if (rt_strstr("abcdef", "def") == 0) return 4;
    if (rt_strchr("abc", 'b') == 0) return 6;
    if (rt_strrchr("abcb", 'b') == 0) return 7;
    if (rt_strncmp("abcd", "abce", 4) >= 0) return 8;
    return 42;
}
