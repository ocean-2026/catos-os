/* case: 332-neg-fp-modulo.c
 * category: float
 * baseline: PASS
 * feature: 负向：double 做 % 取模
 * expect: reject
 */
int ce_main(int argc, char **argv) { double a = 5.5; return (int)(a % 2.0); }
