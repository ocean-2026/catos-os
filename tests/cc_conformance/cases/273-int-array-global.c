/* case: 273-int-array-global.c
 * category: init-list
 * baseline: PASS
 * feature: 全局整型数组下标求和
 */
int g[3] = { 4, 5, 6 }; int ce_main(int argc, char **argv) { return g[0] + g[2]; }
