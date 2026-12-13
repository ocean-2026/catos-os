/* case: 228-func-two-ptr.c
 * category: func-pointer
 * baseline: PASS
 * feature: 两指针作函数参数
 */
int f(int *a, int *b) { return *a + *b; } int ce_main(int argc, char **argv) { int x = 1; int y = 2; return f(&x, &y); }
