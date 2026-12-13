/* case: 116-for.c
 * category: control-flow
 * baseline: PASS
 * feature: for 循环
 */
int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 5; i++) sum += i; return sum; }
