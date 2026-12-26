/* case: 420-fptr-table.c
 * category: boundary
 * baseline: PASS
 * feature: 三入口函数指针表下标调用
 */
int add(int a, int b) { return a + b; }
int sub(int a, int b) { return a - b; }
int mul(int a, int b) { return a * b; }
int ce_main(int argc, char **argv) {
    int (*ft[3])(int, int);
    ft[0] = add; ft[1] = sub; ft[2] = mul;
    int r = ft[0](3, 4) + ft[1](10, 2) + ft[2](3, 3);
    return r;
}
