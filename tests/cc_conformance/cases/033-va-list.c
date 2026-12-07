/* case: 033-va-list.c
 * category: variadic
 * baseline: PASS
 * feature: <stdarg.h> 的 va_list 类型（不透明指针；va_arg 仍属 B3-3）
 */
#include <stdarg.h>
int ce_main(int argc, char **argv) {
    va_list ap; ap = 0;
    return ap == 0 ? 0 : 1;
}
