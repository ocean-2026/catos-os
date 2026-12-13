/* case: 147-const-ptr.c
 * category: const-semantics
 * baseline: FAIL
 * feature: 指向 const 的指针赋值（缺口：const 指针限定未区分）
 */
int ce_main(int argc, char **argv) { const int *p; int v = 3; p = &v; return *p; }
