/* case: 037-brace-global-array.c
 * category: init-list
 * baseline: PASS
 * feature: 全局一维数组花括号初始化
 */
int g_a[4] = { 1, 2, 3, 4 };
int ce_main(int argc, char **argv) { return g_a[0]; }
