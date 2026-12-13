/* case: 091-pointer-step-int.c
 * category: array-decay
 * baseline: PASS
 * feature: int 指针 p=p+1 步进后取下标
 */
int ce_main(int argc, char **argv) {
    int a[3]; a[0] = 1; a[1] = 2; a[2] = 3;
    int *p = a; p = p + 1;
    return p[0];
}
