/* case: 340-global-double-array-int.c
 * category: double
 * baseline: PASS
 * feature: 全局 double 数组整型常量初始化
 * exit: 30
 */
double a[2] = { 1, 2 };
int ce_main(int argc, char **argv) { return (int)((a[0] + a[1]) * 10.0); }
