/* case: 391-struct-assign-call-two-vars.c
 * category: struct-member
 * baseline: PASS
 * feature: 两次返回调用分别赋给不同变量互不覆盖
 * exit: 18
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    struct p8 q; struct p8 r; q = mk(3, 4); r = mk(5, 6);
    return q.x + q.y + r.x + r.y;
}
