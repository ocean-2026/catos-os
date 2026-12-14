/* case: 269-static-global-2.c
 * category: type-decl
 * baseline: PASS
 * feature: 静态全局数组初始化
 */
static int g[3] = { 1, 2, 3 }; int ce_main(int argc, char **argv) { return g[2]; }
