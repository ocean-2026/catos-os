/* case: 324-double-scientific.c
 * category: double
 * baseline: PASS
 * feature: 科学计数法字面量（float/double）
 * exit: 13
 */
int ce_main(int argc, char **argv) { double a = 1.5e2; double b = 2.5e-1; float c = 1.0e2f; return (int)((a * b + c) / 10.0); }
