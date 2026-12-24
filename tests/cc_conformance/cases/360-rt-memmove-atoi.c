/* case: 360-rt-memmove-atoi.c
 * category: runtime
 * baseline: PASS
 * feature: freestanding 运行时：memmove/atoi 正负号
 * exit: 42
 */
#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    char y[16];
    rt_memmove(y, "hello", 6);
    if (rt_strcmp(y, "hello") != 0) return 1;
    if (rt_atoi("+123") != 123) return 2;
    if (rt_atoi("-7") != -7) return 3;
    return 42;
}
