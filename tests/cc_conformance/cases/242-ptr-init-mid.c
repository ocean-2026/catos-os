/* case: 242-ptr-init-mid.c
 * category: pointer
 * baseline: PASS
 * feature: 指针初始化到数组中部
 */
int ce_main(int argc, char **argv) { int a[4]; int *p = &a[2]; return p - a; }
