/* case: 188-compare-chain.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 链式比较 &&
 */
int ce_main(int argc, char **argv) { int a = 3; int b = 4; int c = 5; return a < b && b < c; }
