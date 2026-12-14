/* case: 090-array-2d-rw.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组写入与回读
 */
int ce_main(int argc, char **argv) {
    int g[2][3]; g[1][2] = 9;
    return g[1][2];
}
