/* case: 124-2d-param.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组形参传入
 */
int f(int m[2][3]) { return m[0][0]; }
int ce_main(int argc, char **argv) { int a[2][3]; return f(a); }
