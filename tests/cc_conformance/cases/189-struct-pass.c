/* case: 189-struct-pass.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体传参
 */
struct point { int x; int y; }; int f(struct point p) { return p.x; } int ce_main(int argc, char **argv) { struct point q; q.x = 5; return f(q); }
