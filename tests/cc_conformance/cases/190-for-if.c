/* case: 190-for-if.c
 * category: control-flow
 * baseline: PASS
 * feature: for 内嵌 if/else
 */
int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 5; i++) { if (i == 3) sum += 10; else sum += 1; } return sum; }
