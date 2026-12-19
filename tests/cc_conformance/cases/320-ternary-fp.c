/* case: 320-ternary-fp.c
 * category: double
 * baseline: PASS
 * feature: double 条件表达式
 * exit: 7
 */
int ce_main(int argc, char **argv) { double x = 2.0; double y = (x > 1.0) ? 3.5 : 1.5; return (int)(y * 2.0); }
