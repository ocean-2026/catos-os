/* case: 035-va-start.c
 * category: variadic
 * baseline: FAIL
 * feature: va_start 宏
 */
int f(int x, ...) {
    va_list ap; va_start(ap, x);
    return x;
}
int ce_main(int argc, char **argv) { return f(1); }
