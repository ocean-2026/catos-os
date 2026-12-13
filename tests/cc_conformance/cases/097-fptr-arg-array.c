/* case: 097-fptr-arg-array.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组退化指针传入函数读取
 */
int f(int *p) { return p[0]; }
int ce_main(int argc, char **argv) {
    int a[2]; a[0] = 7;
    return f(a);
}
