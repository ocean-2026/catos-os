/* case: 236-compound-chain.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 复合赋值链式 +=
 */
int ce_main(int argc, char **argv) { int x = 12; x += 3; x *= 2; return x; }
