/* case: 144-enum-basic.c
 * category: type-decl
 * baseline: FAIL
 * feature: 枚举类型声明与枚举常量（缺口：enum 未实现）
 */
enum color { RED, GREEN, BLUE };
int ce_main(int argc, char **argv) { enum color c = GREEN; return c; }
