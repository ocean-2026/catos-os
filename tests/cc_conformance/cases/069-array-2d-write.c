/* case: 069-array-2d-write.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组写入与回读
 */
int ce_main(int argc, char **argv) {
    int g[2][3];
    g[1][2] = 9;
    int h = g[1][2];
    return h;
}
