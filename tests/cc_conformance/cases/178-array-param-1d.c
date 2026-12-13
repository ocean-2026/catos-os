/* case: 178-array-param-1d.c
 * category: array-decay
 * baseline: PASS
 * feature: 一维数组形参传入
 */
int sum(int a[], int n) { return a[0]; } int ce_main(int argc, char **argv) { int v[2]; v[0] = 5; return sum(v, 2); }
