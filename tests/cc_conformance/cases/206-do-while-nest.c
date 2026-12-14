/* case: 206-do-while-nest.c
 * category: control-flow
 * baseline: PASS
 * feature: do-while 内嵌 while
 */
int ce_main(int argc, char **argv) { int i = 0, sum = 0; do { int j = 0; while (j < 2) { sum++; j++; } i++; } while (i < 3); return sum; }
