/* case: 029-fptr-call.c
 * category: func-pointer
 * baseline: FAIL
 * feature: 通过函数指针调用
 */
int add(int a, int b) { return a + b; }
int ce_main(int argc, char **argv) {
    int (*fp)(int, int);
    return (*fp)(1, 2);
}
