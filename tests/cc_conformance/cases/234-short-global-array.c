/* case: 234-short-global-array.c
 * category: arith-promotion
 * baseline: PASS
 * feature: short 全局数组初始化
 */
short g[2] = { -1, 2 }; int ce_main(int argc, char **argv) { return g[1]; }
