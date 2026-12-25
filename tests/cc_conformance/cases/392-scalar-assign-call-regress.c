/* case: 392-scalar-assign-call-regress.c
 * category: struct-member
 * baseline: PASS
 * feature: 标量返回调用赋值回归（不受结构体分支影响）
 * exit: 7
 */
int mk(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int q; q = mk(3, 4);
    return q;
}
