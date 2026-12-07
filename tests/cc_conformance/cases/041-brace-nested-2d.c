/* case: 041-brace-nested-2d.c
 * category: init-list
 * baseline: FAIL
 * feature: 嵌套花括号（二维数组初始化）
 */
int ce_main(int argc, char **argv) {
    int a[2][2] = { { 1, 2 }, { 3, 4 } };
    return a[1][1];
}
