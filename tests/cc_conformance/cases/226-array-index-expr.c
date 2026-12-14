/* case: 226-array-index-expr.c
 * category: array-decay
 * baseline: PASS
 * feature: 下标表达式 a[i+1]
 */
int ce_main(int argc, char **argv) { int a[4] = { 10, 20, 30, 40 }; int i = 2; return a[i + 1]; }
