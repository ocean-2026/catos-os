/* case: 038-brace-local-array.c
 * category: init-list
 * baseline: PASS
 * feature: 局部一维数组花括号初始化
 */
int ce_main(int argc, char **argv) {
    int l_a[3] = { 5, 6, 7 };
    return l_a[1];
}
