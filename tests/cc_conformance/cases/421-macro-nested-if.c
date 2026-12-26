/* case: 421-macro-nested-if.c
 * category: boundary
 * baseline: PASS
 * feature: 对象宏/函数式宏与嵌套 #if/#ifdef
 */
#define A 2
#define B 3
#define MUL(x, y) ((x) * (y))
int ce_main(int argc, char **argv) {
#if defined(A)
#if B > 0
    int r = MUL(A, B);
#else
    int r = 0;
#endif
#else
    int r = 1;
#endif
    return r;
}
