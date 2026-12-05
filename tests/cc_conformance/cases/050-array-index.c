/* case: 050-array-index.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组下标访问
 */
int ce_main(int argc, char **argv) {
    int a[3]; a[0] = 1; a[1] = 2; a[2] = 3;
    return a[2];
}
