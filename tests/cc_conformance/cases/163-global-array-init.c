/* case: 163-global-array-init.c
 * category: init-list
 * baseline: PASS
 * feature: 全局数组初始化列表
 */
int g[3] = { 7, 8, 9 }; int ce_main(int argc, char **argv) { return g[1]; }
