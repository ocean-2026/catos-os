/* case: 384-struct-ret-nested.c
 * category: struct-member
 * baseline: PASS
 * feature: 嵌套结构体值返回，调用结果取外层标量成员
 * exit: 3
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; };
struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 4).x;
}
