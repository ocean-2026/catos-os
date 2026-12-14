/* case: 291-ptr-local-2.c
 * category: pointer
 * baseline: PASS
 * feature: 局部指针取址加一
 */
int ce_main(int argc, char **argv) { int v = 9; int *p = &v; return *p + 1; }
