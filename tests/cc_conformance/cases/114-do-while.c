/* case: 114-do-while.c
 * category: control-flow
 * baseline: PASS
 * feature: do-while 循环
 */
int ce_main(int argc, char **argv) { int i = 0, sum = 0; do { sum += i; i++; } while (i < 5); return sum; }
