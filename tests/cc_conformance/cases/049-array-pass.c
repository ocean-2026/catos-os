/* case: 049-array-pass.c
 * category: array-decay
 * baseline: PASS
 * feature: 一维数组传入函数（退化为指针）
 */
int sum2(int *p) { return p[0] + p[1]; }
int ce_main(int argc, char **argv) {
    int a[2]; a[0] = 3; a[1] = 4;
    return sum2(a);
}
