/* case: 304-double-div.c
 * category: double
 * baseline: PASS
 * feature: double 除法
 * exit: 25
 */
int ce_main(int argc, char **argv) { double x = 1.0; return (int)(x / 4.0 * 100.0); }
