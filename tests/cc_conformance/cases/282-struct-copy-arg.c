/* case: 282-struct-copy-arg.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体传参回读
 */
struct point { int x; }; int f(struct point p) { return p.x; } int ce_main(int argc, char **argv) { struct point q; q.x = 7; return f(q); }
