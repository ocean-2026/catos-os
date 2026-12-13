/* case: 198-ptr-local-init.c
 * category: pointer
 * baseline: PASS
 * feature: 局部指针初始化取址
 */
int ce_main(int argc, char **argv) { int a = 2; int *p = &a; return *p; }
