/* case: 361-array-2d-local-decl.c
 * category: multi-array
 * baseline: PASS
 * feature: 二维数组声明与下标读写（char op[8][64]）
 * exit: 120
 */
int ce_main(int argc, char **argv) {
    char op[8][64];
    op[3][4] = 'x';
    return op[3][4];
}
