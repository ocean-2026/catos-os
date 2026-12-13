/* case: 105-pointer-array-param.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组形参声明传入函数
 */
int f(int a[], int n) { return a[0]; }
int ce_main(int argc, char **argv) {
    int v[2]; v[0] = 3;
    return f(v, 2);
}
