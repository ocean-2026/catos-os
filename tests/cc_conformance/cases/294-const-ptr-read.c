/* case: 294-const-ptr-read.c
 * category: pointer
 * baseline: PASS
 * feature: 指向 const 的指针读值
 */
int ce_main(int argc, char **argv) { int v = 6; const int *p = &v; return *p; }
