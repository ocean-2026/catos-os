/* case: 283-if-nested.c
 * category: control-flow
 * baseline: PASS
 * feature: if 内嵌 if
 */
int ce_main(int argc, char **argv) { int x = 5; if (x > 3) { if (x > 4) return 1; } return 0; }
