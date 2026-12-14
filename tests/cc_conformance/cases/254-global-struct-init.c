/* case: 254-global-struct-init.c
 * category: struct-member
 * baseline: FAIL
 * feature: 全局结构体花括号初始化（缺口：brace init on scalar）
 */
struct point { int x; int y; }; struct point g = { 2, 3 }; int ce_main(int argc, char **argv) { return g.x + g.y; }
