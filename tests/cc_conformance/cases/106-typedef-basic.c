/* case: 106-typedef-basic.c
 * category: type-decl
 * baseline: PASS
 * feature: typedef 基本类型别名
 */
typedef int myint;
int ce_main(int argc, char **argv) { myint x = 3; return x; }
