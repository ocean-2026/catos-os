/* case: 303-float-arith.c
 * category: float
 * baseline: PASS
 * feature: float 除与减
 * exit: 35
 */
int ce_main(int argc, char **argv) { float a = 7.5f; float b = 2.5f; int r = (int)(a / b); return r * 10 + (int)(a - b); }
