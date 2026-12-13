/* case: 108-static-global.c
 * category: type-decl
 * baseline: PASS
 * feature: 全局 static 声明
 */
static int g = 5;
int ce_main(int argc, char **argv) { return g; }
