/* case: 205-for-while-nest.c
 * category: control-flow
 * baseline: PASS
 * feature: for 内嵌 while 循环
 */
int ce_main(int argc, char **argv) { int i, j, sum = 0; for (i = 0; i < 3; i++) { j = 0; while (j < 2) { sum++; j++; } } return sum; }
