/* case: 285-do-while-expr.c
 * category: control-flow
 * baseline: PASS
 * feature: do-while 累加
 */
int ce_main(int argc, char **argv) { int i = 0, s = 0; do { s += i; i++; } while (i < 4); return s; }
