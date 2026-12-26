/* case: 403-va-mixed-pointer-int.c
 * category: variadic
 * baseline: PASS
 * feature: va_arg 先取 char* 指针槽再取 int 不错位（G-VA-1）
 * exit: 7
 */
#include <stdarg.h>
#include <string.h>
int f(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char *s = va_arg(ap, char *);
    int n = va_arg(ap, int);
    va_end(ap);
    return n + (strlen(s) - 5);
}
int ce_main(int argc, char **argv) { return f("x", "bravo", 7); }
