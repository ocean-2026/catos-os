/* case: 309-int-double-conv.c
 * category: double
 * baseline: PASS
 * feature: int 与 double 双向转换
 * exit: 207
 */
int ce_main(int argc, char **argv) { double d = 7; int n = (int)(d * 2.5); double e = -3.9; int m = (int)e; return n * 10 + m + 40; }
