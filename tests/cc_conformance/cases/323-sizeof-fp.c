/* case: 323-sizeof-fp.c
 * category: float
 * baseline: PASS
 * feature: sizeof float/double/指针
 * exit: 484
 */
int ce_main(int argc, char **argv) { return (int)(sizeof(float) * 100 + sizeof(double) * 10 + sizeof(double *)); }
