/* case: 047-array-2d-param.c
 * category: multi-array
 * baseline: FAIL
 * feature: 二维数组形参
 */
int f(int m[2][3]) { return m[0][0]; }
int ce_main(int argc, char **argv) { return f(0); }
