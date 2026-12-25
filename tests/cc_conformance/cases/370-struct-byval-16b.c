/* case: 370-struct-byval-16b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体按值传参 16B（四成员求和）
 * exit: 10
 */
struct s16 { int a; int b; int c; int d; };
int f(struct s16 q) { return q.a + q.b + q.c + q.d; }
int ce_main(int argc, char **argv) {
    struct s16 v; v.a = 1; v.b = 2; v.c = 3; v.d = 4;
    return f(v);
}
