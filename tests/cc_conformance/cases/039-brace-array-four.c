/* case: 039-brace-array-four.c
 * category: init-list
 * baseline: PASS
 * feature: 四元素数组常量初始化
 */
int g_a[4] = { 10, 20, 30, 40 };
int ce_main(int argc, char **argv) { return g_a[3]; }
