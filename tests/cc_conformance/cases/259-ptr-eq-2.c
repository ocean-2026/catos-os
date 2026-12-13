/* case: 259-ptr-eq-2.c
 * category: pointer
 * baseline: PASS
 * feature: 指针相等比较 2
 */
int ce_main(int argc, char **argv) { int a[2]; int *p = a; int *q = a; return p == q; }
