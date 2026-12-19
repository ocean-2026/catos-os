/* case: 338-global-double-int-init.c
 * category: double
 * baseline: PASS
 * feature: 全局 double 标量整型常量初始化
 * exit: 10
 */
double g = 5;
int ce_main(int argc, char **argv) { return (int)(g * 2.0); }
