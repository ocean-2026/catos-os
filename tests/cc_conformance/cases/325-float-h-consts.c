/* case: 325-float-h-consts.c
 * category: headers
 * baseline: PASS
 * feature: <float.h> 常量数值可用
 * exit: 7
 */
#include <float.h>
int ce_main(int argc, char **argv) { int r = 0; if (FLT_RADIX == 2) r += 1; if (FLT_MAX > 3.0e38f) r += 2; if (DBL_EPSILON < 2.3e-16) r += 4; return r; }
