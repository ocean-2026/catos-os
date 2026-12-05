/* case: 046-array-2d-index.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组下标访问（行跨度按内维缩放）
 */
int ce_main(int argc, char **argv) {
    int a[2][3];
    return a[1][2];
}
