/* case: 380-struct-assign-24b.c
 * category: struct-member
 * baseline: PASS
 * feature: 整结构体赋值 24B（首末成员求和）
 * exit: 12
 */
struct s24 { int a; int b; int c; int d; int e; int f; };
int ce_main(int argc, char **argv) {
    struct s24 v; v.a = 3; v.b = 1; v.c = 1; v.d = 1; v.e = 1; v.f = 9;
    struct s24 r; r = v;
    return r.a + r.f;
}
