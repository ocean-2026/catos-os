/* case: 141-3d-decl.c
 * category: multi-array
 * baseline: PASS
 * feature: 三维数组声明与下标
 */
int ce_main(int argc, char **argv) { int a[2][2][2]; return a[0][0][0]; }
