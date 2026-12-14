/* case: 255-const-array-ptr.c
 * category: const-semantics
 * baseline: FAIL
 * feature: const 数组指针（缺口：常量表达式未知标识符）
 */
const int a[3] = { 1, 2, 3 }; const int *p = a; int ce_main(int argc, char **argv) { return p[1]; }
