/* case: 181-nested-ternary.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 嵌套条件表达式
 */
int ce_main(int argc, char **argv) { int a = 2; return a == 1 ? 10 : a == 2 ? 20 : 30; }
