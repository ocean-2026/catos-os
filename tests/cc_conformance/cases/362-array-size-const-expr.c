/* case: 362-array-size-const-expr.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组尺寸用常量表达式（enum 乘法+加法）
 * exit: 9
 */
enum { N = 5, M = 4 };
int ce_main(int argc, char **argv) {
    char a[N * M + 2];
    a[19] = 9;
    return a[19];
}
