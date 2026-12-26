/* case: 423-nested-call-expr.c
 * category: boundary
 * baseline: PASS
 * feature: 表达式内深层嵌套函数调用
 */
int f(int x) { return x + 1; }
int g(int x) { return x * 2; }
int ce_main(int argc, char **argv) {
    int r = f(g(f(2))) + g(f(g(3)));
    return r;
}
