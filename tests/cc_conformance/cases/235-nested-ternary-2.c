/* case: 235-nested-ternary-2.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 嵌套条件表达式 2
 */
int ce_main(int argc, char **argv) { int a = 5; return a < 0 ? 0 : a < 10 ? 1 : 2; }
