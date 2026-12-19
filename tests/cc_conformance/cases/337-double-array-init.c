/* case: 337-double-array-init.c
 * category: double
 * baseline: PASS
 * feature: double 局部数组初始化
 * exit: 16
 */
int ce_main(int argc, char **argv) { double a[2] = { 1.25, 2.75 }; double s = a[0] + a[1]; return (int)(s * 4.0); }
