/* case: 096-fptr-call-mul.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数指针赋值后调用乘法
 */
int mul(int a, int b) { return a * b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int); fp = mul;
    return fp(3, 4);
}
