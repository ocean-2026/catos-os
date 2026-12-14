/* case: 113-ptr-lt.c
 * category: pointer
 * baseline: PASS
 * feature: 指针小于比较 <
 */
int ce_main(int argc, char **argv) { int a[2]; int *p = a; int *q = a + 1; return p < q; }
