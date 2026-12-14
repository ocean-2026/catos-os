/* case: 152-comma.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 逗号表达式 (1,2,3)
 */
int ce_main(int argc, char **argv) { int x = (1, 2, 3); return x; }
