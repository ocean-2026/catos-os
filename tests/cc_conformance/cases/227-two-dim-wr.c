/* case: 227-two-dim-wr.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组写入回读
 */
int ce_main(int argc, char **argv) { int m[2][2]; m[0][0] = 1; m[1][1] = 2; return m[0][0] + m[1][1]; }
