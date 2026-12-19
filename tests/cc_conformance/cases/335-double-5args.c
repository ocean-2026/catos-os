/* case: 335-double-5args.c
 * category: float
 * baseline: PASS
 * feature: 五参数混合 double 栈偏移
 * exit: 16
 */
double f(int a, double b, int c, double d, int e) { return a + b + c + d + e; }
int ce_main(int argc, char **argv) { return (int)f(1, 2.5, 3, 4.5, 5); }
