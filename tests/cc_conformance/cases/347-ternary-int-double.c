/* case: 347-ternary-int-double.c
 * category: double
 * baseline: PASS
 * feature: 三元表达式 int/double 混合提升
 * exit: 5
 */
int ce_main(int argc, char **argv) { int a = 1; double d = (argc > 1) ? a : 2.5; return (int)(d * 2.0); }
