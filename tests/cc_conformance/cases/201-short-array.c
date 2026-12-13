/* case: 201-short-array.c
 * category: arith-promotion
 * baseline: PASS
 * feature: short 数组初始化
 */
int ce_main(int argc, char **argv) { short s[2] = { -1, 2 }; return s[1]; }
