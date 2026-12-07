/* case: 059-include-limits.c
 * category: headers
 * baseline: FAIL
 * feature: #include <limits.h> + 极限宏常量
 */
#include <limits.h>
int ce_main(int argc, char **argv) {
    int v = INT_MAX;
    return v;
}
