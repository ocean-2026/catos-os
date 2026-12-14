/* case: 143-nested-call.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数嵌套调用 f1(f2(x))
 */
int f(int x) { return x * 2; } int g(int x) { return f(x) + 1; }
int ce_main(int argc, char **argv) { return g(3); }
