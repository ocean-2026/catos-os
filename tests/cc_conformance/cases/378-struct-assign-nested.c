/* case: 378-struct-assign-nested.c
 * category: struct-member
 * baseline: PASS
 * feature: 嵌套结构体整赋值（外层+内层成员读取）
 * exit: 6
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; };
int ce_main(int argc, char **argv) {
    struct outer a; a.x = 1; a.i.u = 2; a.i.v = 3;
    struct outer b; b = a;
    return b.x + b.i.u + b.i.v;
}
