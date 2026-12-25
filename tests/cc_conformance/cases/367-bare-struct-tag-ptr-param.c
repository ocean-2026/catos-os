/* case: 367-bare-struct-tag-ptr-param.c
 * category: struct-member
 * baseline: PASS
 * feature: 形参裸 struct tag 指针（免 typedef）
 * exit: 7
 */
struct point { int x; int y; };
int f(struct point *p) { return p->x; }
int ce_main(int argc, char **argv) {
    struct point q; q.x = 7; q.y = 8;
    return f(&q);
}
