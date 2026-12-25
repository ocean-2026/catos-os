/* case: 357-rt-str-mem-atoi.c
 * category: runtime
 * baseline: PASS
 * feature: freestanding 运行时：strcpy/strcmp/strlen/memcpy/memcmp/memset/atoi
 * exit: 42
 */
#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    char a[16]; char b[16]; char m[16];
    rt_strcpy(a, "hello");
    rt_strcpy(b, "hello");
    if (rt_strcmp(a, b) != 0) return 1;
    if (rt_strlen(a) != 5) return 2;
    rt_memcpy(m, a, 6);
    if (rt_memcmp(m, a, 6) != 0) return 3;
    rt_memset(m, 0, 16);
    if (m[0] != 0) return 9;
    if (rt_atoi("  -42") != -42) return 5;
    return 42;
}
