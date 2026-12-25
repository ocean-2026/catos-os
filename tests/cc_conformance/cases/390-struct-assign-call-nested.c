/* case: 390-struct-assign-call-nested.c
 * category: struct-member
 * baseline: PASS
 * feature: 嵌套结构体赋值接收返回调用
 * exit: 3
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; };
struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }
int ce_main(int argc, char **argv) {
    struct outer q; q = mk(3, 4);
    return q.x;
}
