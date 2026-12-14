/* case: 243-struct-two-member.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体两成员相减
 */
struct point { int x; int y; }; int ce_main(int argc, char **argv) { struct point p; p.x = 1; p.y = 2; return p.y - p.x; }
