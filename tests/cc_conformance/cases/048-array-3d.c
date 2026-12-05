/* case: 048-array-3d.c
 * category: multi-array
 * baseline: FAIL
 * feature: 三维数组声明
 */
int ce_main(int argc, char **argv) {
    int a[2][2][2];
    return a[0][0][0];
}
