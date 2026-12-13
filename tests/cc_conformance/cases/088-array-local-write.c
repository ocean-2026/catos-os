/* case: 088-array-local-write.c
 * category: array-decay
 * baseline: PASS
 * feature: 局部数组下标写入回读
 */
int ce_main(int argc, char **argv) {
    int a[3]; a[1] = 9;
    return a[1];
}
