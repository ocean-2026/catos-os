/* case: 107-static-local.c
 * category: type-decl
 * baseline: PASS
 * feature: 局部 static 声明
 */
int ce_main(int argc, char **argv) { static int s = 2; return s; }
