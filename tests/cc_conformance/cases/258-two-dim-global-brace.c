/* case: 258-two-dim-global-brace.c
 * category: multi-array
 * baseline: FAIL
 * feature: 二维数组嵌套花括号初始化（缺口：bad array initialiser）
 */
int m[2][2] = { { 1, 2 }, { 3, 4 } }; int ce_main(int argc, char **argv) { return m[1][0]; }
