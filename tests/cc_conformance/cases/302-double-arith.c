/* case: 302-double-arith.c
 * category: double
 * baseline: PASS
 * feature: double 四则混合
 * exit: 25
 */
int ce_main(int argc, char **argv) { double a = 3.5; double b = 1.25; return (int)((a + b) * 10.0 - (a - b) * 10.0); }
