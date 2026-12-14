/* case: 266-enum-gap-2.c
 * category: type-decl
 * baseline: PASS
 * feature: 具名枚举常量取值（enum 类型声明仍缺口）
 */
enum e { ONE, TWO }; int ce_main(int argc, char **argv) { return TWO; }
