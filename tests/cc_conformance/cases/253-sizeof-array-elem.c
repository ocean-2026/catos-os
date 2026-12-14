/* case: 253-sizeof-array-elem.c
 * category: sizeof
 * baseline: FAIL
 * feature: sizeof 数组元素表达式（缺口：sizeof 仅接受类型）
 */
int ce_main(int argc, char **argv) { int a[4]; return (int)sizeof(a[0]); }
