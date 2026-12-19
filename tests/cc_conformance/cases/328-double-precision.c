/* case: 328-double-precision.c
 * category: double
 * baseline: PASS
 * feature: double 1/3 精度
 * exit: 1000
 */
int ce_main(int argc, char **argv) { double x = 1.0 / 3.0; return (int)(x * 3000.0); }
