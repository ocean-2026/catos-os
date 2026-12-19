/* case: 326-double-mixed-args.c
 * category: float
 * baseline: PASS
 * feature: int/double 交替形参栈布局
 * exit: 13
 */
double mix(int a, double b, int c, double d) { return a + b * 2.0 + c * 3 + d * 4.0; }
int ce_main(int argc, char **argv) { return (int)mix(1, 0.5, 2, 1.25); }
