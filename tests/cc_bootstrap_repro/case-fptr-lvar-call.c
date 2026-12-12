/* P9: typedef'd function pointer lands in a local slot, then is called
 * through the variable directly (`fp(1,2)`, no explicit dereference).
 * Must return 3.  Complements P8, which calls through `(*fp)(1,2)`. */
int add(int a, int b) { return a + b; }
typedef int (*fp_t)(int, int);
int ce_main(int argc, char **argv) {
    fp_t fp;
    fp = add;
    return fp(1, 2);
}
