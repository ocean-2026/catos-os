/* case: 028-fptr-decl.c
 * category: func-pointer
 * baseline: FAIL
 * feature: 函数指针声明
 */
int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    return 0;
}
