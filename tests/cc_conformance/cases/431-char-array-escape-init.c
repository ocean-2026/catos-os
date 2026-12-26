/* case: 431-char-array-escape-init.c
 * category: boundary
 * baseline: PASS
 * feature: 字符数组按转义字符常量列表初始化
 */
int ce_main(int argc, char **argv) {
    char a[] = {'a', '\n', '\t', '\0'};
    return a[0] + a[2];
}
