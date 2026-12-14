/* case: 115-while.c
 * category: control-flow
 * baseline: PASS
 * feature: while 循环
 */
int ce_main(int argc, char **argv) { int i = 0, sum = 0; while (i < 5) { sum += i; i++; } return sum; }
