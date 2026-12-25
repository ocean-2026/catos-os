/* case: 395-struct-ret-deep-chain-2lvl.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体返回调用结果两层成员链 f().i.u（嵌套 struct 保留基址）
 * exit: 4
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; };
struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 4).i.u;
}
