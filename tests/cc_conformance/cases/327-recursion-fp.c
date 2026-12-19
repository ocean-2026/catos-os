/* case: 327-recursion-fp.c
 * category: double
 * baseline: PASS
 * feature: 递归函数返回 double
 * exit: 15
 */
double sumto(int n) { if (n <= 0) return 0.0; return n + sumto(n - 1); }
int ce_main(int argc, char **argv) { return (int)sumto(5); }
