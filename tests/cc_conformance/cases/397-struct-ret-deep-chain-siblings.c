/* case: 397-struct-ret-deep-chain-siblings.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体返回调用嵌套链取内层兄弟 + 外层标量（两次调用求和）
 * exit: 10
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; };
struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 4).i.v + mk(3, 4).x;
}
