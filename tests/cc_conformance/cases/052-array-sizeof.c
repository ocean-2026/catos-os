/* case: 052-array-sizeof.c
 * category: array-decay
 * baseline: PASS
 * feature: sizeof 数组（现状按符号记录宽度）
 */
int ce_main(int argc, char **argv) {
    int a[4];
    return (int)sizeof(a);
}
