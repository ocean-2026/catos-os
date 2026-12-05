/* case: 036-va-arg.c
 * category: variadic
 * baseline: FAIL
 * feature: va_arg 取参
 */
int f(int x, ...) {
    va_list ap; va_start(ap, x);
    int y = va_arg(ap, int);
    return y;
}
int ce_main(int argc, char **argv) { return f(1, 2); }
