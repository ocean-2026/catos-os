/* case: 058-include-iso646.c
 * category: headers
 * baseline: PASS
 * feature: <iso646.h> and/not/or 别名运行值
 * exit: 42
 */
#include <iso646.h>
int ce_main(int argc, char **argv) {
    int a = 1; int b = 0;
    if (a and not b) return 42;
    if (a or b) return 1;
    return 0;
}
