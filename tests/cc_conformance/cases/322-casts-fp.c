/* case: 322-casts-fp.c
 * category: float
 * baseline: PASS
 * feature: int/float/double 互转强转
 * exit: 67
 */
int ce_main(int argc, char **argv) { double d = 3.7; int i = (int)d; float f = (float)d; double e = (double)i + f; return (int)(e * 10.0); }
