/* case: 284-for-two-var.c
 * category: control-flow
 * baseline: PASS
 * feature: for 单变量累加
 */
int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 4; i++) sum += i; return sum; }
