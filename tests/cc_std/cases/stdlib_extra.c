/* case: stdlib_extra.c
 * category: cc_std
 * feature: abs/atof/strtod 解析对拍（十进制）
 * exit: 42
 */
#include <stdlib.h>

int ce_main(int argc, char **argv) {
    double v;
    double a;

    if (abs(-42) != 42) return 101;
    v = strtod("12.5", 0);
    a = atof("3.25");
    if (v < 12.49 || v > 12.51) return 103;
    if (a < 3.24 || a > 3.26) return 102;
    return 42;
}
