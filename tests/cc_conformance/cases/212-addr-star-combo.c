/* case: 212-addr-star-combo.c
 * category: pointer
 * baseline: PASS
 * feature: &* 组合解引用
 */
int ce_main(int argc, char **argv) { int a = 3; int *p = &a; return *(&a); }
