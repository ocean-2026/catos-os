/* case: 412-array-3d-flat.c
 * category: boundary
 * baseline: PASS
 * feature: 三维数组扁平初始化与下标访问
 */
int ce_main(int argc, char **argv) {
    int a[2][2][2] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int r = a[1][1][1] + a[0][0][0];
    return r;
}
