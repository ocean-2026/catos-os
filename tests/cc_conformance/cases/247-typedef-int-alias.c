/* case: 247-typedef-int-alias.c
 * category: type-decl
 * baseline: PASS
 * feature: typedef 整型别名
 */
typedef int myint; int ce_main(int argc, char **argv) { myint a = 5; return a; }
