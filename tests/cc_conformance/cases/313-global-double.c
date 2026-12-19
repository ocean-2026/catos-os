/* case: 313-global-double.c
 * category: double
 * baseline: PASS
 * feature: 全局 double 读写
 * exit: 23
 */
double g = 4.25;
int ce_main(int argc, char **argv) { g = g + 1.5; return (int)(g * 4.0); }
