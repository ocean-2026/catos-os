/* case: 203-static-global-array.c
 * category: type-decl
 * baseline: PASS
 * feature: 全局 static 数组初始化
 */
static int g[2] = { 1, 2 }; int ce_main(int argc, char **argv) { return g[0]; }
