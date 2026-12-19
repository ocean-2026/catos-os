/* case: 339-global-double-neg-int.c
 * category: double
 * baseline: PASS
 * feature: 全局 double 负整数初始化
 * exit: 3
 */
double g = -7;
int ce_main(int argc, char **argv) { return (int)(g + 10.0); }
