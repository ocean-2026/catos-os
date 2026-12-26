/* case: 411-deep-nested-paren.c
 * category: boundary
 * baseline: PASS
 * feature: 深层嵌套括号与数组下标表达式
 */
int ce_main(int argc, char **argv) {
    int a = 3, b = 4, c = 5, d = 6;
    int r = (((a + b) * (c - d)));
    int e = (((r + a) - (b * c)));
    return e;
}
