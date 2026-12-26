/* case: 404-fptr-array-num-index.c
 * category: function-pointer
 * baseline: PASS
 * feature: 函数指针数组常量下标元素调用 fa[0](a,b)（G-FP-1 NUM 下标）
 * exit: 41
 */
int add(int a, int b) { return a + b; }
int mul(int a, int b) { return a * b; }
int ce_main(int argc, char **argv) {
    int (*fa[2])(int, int);
    fa[0] = add; fa[1] = mul;
    return fa[0](5, 6) + fa[1](5, 6);
}
