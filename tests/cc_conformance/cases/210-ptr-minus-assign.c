/* case: 210-ptr-minus-assign.c
 * category: pointer
 * baseline: PASS
 * feature: 指针 -= 后退后相减
 */
int ce_main(int argc, char **argv) { int a[4]; int *p = a + 3; p -= 2; return p - a; }
