/* case: 225-ptr-deref-chain.c
 * category: pointer
 * baseline: PASS
 * feature: *(p+2) 指针链式解引用
 */
int ce_main(int argc, char **argv) { int a[3] = { 7, 8, 9 }; int *p = a; return *(p + 2); }
