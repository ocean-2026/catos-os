/* case: 409-fptr-param.c
 * category: function-pointer
 * baseline: PASS
 * feature: 函数指针作为形参传入，经变量下标数组选择后间接回调（G-FP-2）
 * exit: 17
 */
int add(int a, int b) { return a + b; }
int mul(int a, int b) { return a * b; }
int apply(int (*f)(int, int), int a, int b) { return f(a, b); }
int ce_main(int argc, char **argv) {
    int (*fa[2])(int, int);
    fa[0] = add; fa[1] = mul;
    int i = 0;
    return apply(fa[i], 5, 6) + apply(fa[1], 2, 3);
}
