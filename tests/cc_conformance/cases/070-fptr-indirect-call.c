/* case: 070-fptr-indirect-call.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数指针赋值后经寄存器 call eax 间接调用
 */
int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = add;
    return fp(2, 3);
}
