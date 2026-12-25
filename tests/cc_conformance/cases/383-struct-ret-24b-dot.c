/* case: 383-struct-ret-24b-dot.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体值返回 24B，调用结果取首/末成员
 * exit: 10
 */
struct s24 { int a; int b; int c; int d; int e; int f; };
struct s24 mk(int a, int f) { struct s24 r; r.a = a; r.b = 1; r.c = 1; r.d = 1; r.e = 1; r.f = f; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 9).a + mk(2, 7).f;
}
