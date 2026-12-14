/* case: 229-static-local-var.c
 * category: type-decl
 * baseline: PASS
 * feature: 局部 static 标量
 */
static int s = 9; int ce_main(int argc, char **argv) { return s + 1; }
