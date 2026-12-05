/* case: 023-union-global.c
 * category: union
 * baseline: FAIL
 * feature: 全局 union 变量
 */
union u { int a; } g;
int ce_main(int argc, char **argv) { g.a = 1; return g.a; }
