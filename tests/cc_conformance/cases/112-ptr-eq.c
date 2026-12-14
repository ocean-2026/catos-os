/* case: 112-ptr-eq.c
 * category: pointer
 * baseline: PASS
 * feature: 指针相等比较 ==
 */
int ce_main(int argc, char **argv) { int a = 1; int b = 2; int *p = &a; int *q = &a; return p == q; }
