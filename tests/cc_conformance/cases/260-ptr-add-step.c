/* case: 260-ptr-add-step.c
 * category: pointer
 * baseline: PASS
 * feature: 指针 += 步进后相减
 */
int ce_main(int argc, char **argv) { int a[4]; int *p = a; p += 2; return p - a; }
