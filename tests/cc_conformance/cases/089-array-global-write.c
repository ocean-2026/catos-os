/* case: 089-array-global-write.c
 * category: array-decay
 * baseline: PASS
 * feature: 全局数组下标写入回读
 */
int g[3];
int ce_main(int argc, char **argv) {
    g[1] = 6;
    return g[1];
}
