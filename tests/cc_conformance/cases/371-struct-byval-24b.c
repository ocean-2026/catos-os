/* case: 371-struct-byval-24b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体按值传参 24B（六成员，首末求和）
 * exit: 12
 */
struct s24 { int a; int b; int c; int d; int e; int f; };
int f(struct s24 q) { return q.a + q.f; }
int ce_main(int argc, char **argv) {
    struct s24 v; v.a = 3; v.b = 1; v.c = 1; v.d = 1; v.e = 1; v.f = 9;
    return f(v);
}
