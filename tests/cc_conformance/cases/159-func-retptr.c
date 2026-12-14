/* case: 159-func-retptr.c
 * category: pointer
 * baseline: PASS
 * feature: 函数返回指针
 */
int *fp(int *p) { return p; } int ce_main(int argc, char **argv) { int v = 3; return *fp(&v); }
