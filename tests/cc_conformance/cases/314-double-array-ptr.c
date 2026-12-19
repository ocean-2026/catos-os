/* case: 314-double-array-ptr.c
 * category: double
 * baseline: PASS
 * feature: double 数组与指针算术
 * exit: 12
 */
int ce_main(int argc, char **argv) { double a[3]; double *p; a[0] = 1.5; a[1] = 2.5; a[2] = 3.5; p = a; p++; return (int)((p[0] + p[1]) * 2.0); }
