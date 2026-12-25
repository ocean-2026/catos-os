/* case: 389-struct-assign-call-24b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体赋值接收返回调用 24B
 * exit: 12
 */
struct s24 { int a; int b; int c; int d; int e; int f; };
struct s24 mk(int a, int f) { struct s24 r; r.a = a; r.b = 1; r.c = 1; r.d = 1; r.e = 1; r.f = f; return r; }
int ce_main(int argc, char **argv) {
    struct s24 q; q = mk(3, 9);
    return q.a + q.f;
}
