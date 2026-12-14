/* case: 245-array-pass-back.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组形参传入回读
 */
int f(int a[]) { return a[1]; } int ce_main(int argc, char **argv) { int v[3] = { 3, 4, 5 }; return f(v); }
