/* case: 311-double-fn-args.c
 * category: float
 * baseline: PASS
 * feature: double 形参/返回值 ABI
 * exit: 27
 */
double add3(double a, double b, int c) { return a + b + c; }
int ce_main(int argc, char **argv) { return (int)(add3(1.25, 2.5, 3) * 4.0); }
