/* case: 060-include-stdalign.c
 * category: headers
 * baseline: PASS
 * feature: <stdalign.h> alignas/alignof 运行值
 * exit: 1
 */
#include <stdalign.h>
int ce_main(int argc, char **argv) {
    alignas(8) int x = 1;
    if (alignof(int) != 4) return 2;
    if (alignof(char) != 1) return 3;
    return x;
}
