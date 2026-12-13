/* case: 174-recursion.c
 * category: control-flow
 * baseline: PASS
 * feature: 递归调用（编译级，运行值未校验）
 */
int f(int n) { if (n <= 0) return 0; return f(n - 1); } int ce_main(int argc, char **argv) { return f(3); }
