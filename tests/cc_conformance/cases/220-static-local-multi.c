/* case: 220-static-local-multi.c
 * category: init-list
 * baseline: PASS
 * feature: 静态局部数组初始化列表
 */
static int s[2] = { 3, 4 }; int ce_main(int argc, char **argv) { return s[0] + s[1]; }
