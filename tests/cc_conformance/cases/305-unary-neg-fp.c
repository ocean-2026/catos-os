/* case: 305-unary-neg-fp.c
 * category: float
 * baseline: PASS
 * feature: 一元负 float/double
 * exit: 5
 */
int ce_main(int argc, char **argv) { double d = 2.5; double e = -d; float f = 1.25f; return (int)((e + f) * -4.0); }
