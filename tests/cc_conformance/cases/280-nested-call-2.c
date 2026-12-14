/* case: 280-nested-call-2.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数嵌套调用 2
 */
int f(int x) { return x - 1; } int g(int x) { return f(x); } int ce_main(int argc, char **argv) { return g(5); }
