/* case: 211-ptr-sub-compare.c
 * category: pointer
 * baseline: PASS
 * feature: 指针相减后大小比较
 */
int ce_main(int argc, char **argv) { int a[4]; int *p = a + 1; int *q = a + 3; return q > p; }
