/* case: 230-global-array-mul.c
 * category: init-list
 * baseline: PASS
 * feature: 全局数组初始化相乘
 */
int a[2] = { 5, 6 }; int ce_main(int argc, char **argv) { return a[0] * a[1]; }
