/* case: 333-neg-fp-bitwise.c
 * category: float
 * baseline: PASS
 * feature: 负向：double 做位运算
 * expect: reject
 */
int ce_main(int argc, char **argv) { double a = 1.0; return (int)(a & 1); }
