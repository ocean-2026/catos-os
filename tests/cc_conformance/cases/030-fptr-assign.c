/* case: 030-fptr-assign.c
 * category: func-pointer
 * baseline: FAIL
 * feature: 函数指针赋值取函数地址
 */
int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    fp = add;
    return 0;
}
