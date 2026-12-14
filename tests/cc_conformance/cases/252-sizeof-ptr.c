/* case: 252-sizeof-ptr.c
 * category: sizeof
 * baseline: FAIL
 * feature: sizeof 指针表达式（缺口：sizeof 仅接受类型）
 */
int ce_main(int argc, char **argv) { int a[3]; return (int)sizeof(&a); }
