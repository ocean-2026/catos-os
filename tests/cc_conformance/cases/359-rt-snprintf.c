/* case: 359-rt-snprintf.c
 * category: runtime
 * baseline: PASS
 * feature: freestanding 运行时：snprintf 多格式 %d %s %x 位置断言
 * exit: 42
 */
#include "cc_rt.h"
int ce_main(int argc, char **argv) {
    char out[24];
    rt_snprintf(out, 24, "%d %s %x", 42, "ok", 255);
    if (out[0] != '4') return 11;
    if (out[1] != '2') return 12;
    if (out[3] != 'o') return 13;
    if (out[4] != 'k') return 14;
    if (out[6] != 'f') return 15;
    if (out[7] != 'f') return 16;
    return 42;
}
