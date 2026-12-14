/* case: 148-anon-enum.c
 * category: type-decl
 * baseline: FAIL
 * feature: 匿名枚举（缺口：enum 未实现）
 */
int ce_main(int argc, char **argv) { enum { ZERO, ONE, TWO } e = TWO; return e; }
