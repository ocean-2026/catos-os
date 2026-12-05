/* case: 051-array-to-pointer.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组名赋值给指针（退化）
 */
int ce_main(int argc, char **argv) {
    int a[3]; a[0] = 1;
    int *p = a;
    return p[0];
}
