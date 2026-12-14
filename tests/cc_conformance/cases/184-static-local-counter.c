/* case: 184-static-local-counter.c
 * category: type-decl
 * baseline: PASS
 * feature: 局部 static 累加
 */
int ce_main(int argc, char **argv) { static int s = 0; s += 1; return s; }
