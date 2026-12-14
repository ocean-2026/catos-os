/* case: 157-ptr-sub.c
 * category: pointer
 * baseline: PASS
 * feature: 指针相减 p-q
 */
int ce_main(int argc, char **argv) { int a[3]; int *p = a + 2; int *q = a; return p - q; }
