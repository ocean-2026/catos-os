/* case: 046-array-2d-index.c
 * category: multi-array
 * baseline: FAIL
 * feature: 二维数组下标访问
 */
int ce_main(int argc, char **argv) {
    int a[2][3];
    return a[1][2];
}
