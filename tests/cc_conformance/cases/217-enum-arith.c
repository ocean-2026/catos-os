/* case: 217-enum-arith.c
 * category: type-decl
 * baseline: PASS
 * feature: 枚举常量参与算术（enum 类型声明仍缺口）
 */
enum { EA = 1, EB = 2 }; int ce_main(int argc, char **argv) { return EA + EB; }
