/* case: 387-struct-assign-call-8b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体赋值接收返回调用 8B，赋后读成员
 * exit: 7
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    struct p8 q; q = mk(3, 4);
    return q.x + q.y;
}
