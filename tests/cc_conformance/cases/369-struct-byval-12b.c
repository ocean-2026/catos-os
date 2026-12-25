/* case: 369-struct-byval-12b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体按值传参 12B（三成员求和）
 * exit: 9
 */
struct s12 { int a; int b; int c; };
int f(struct s12 q) { return q.a + q.b + q.c; }
int ce_main(int argc, char **argv) {
    struct s12 v; v.a = 2; v.b = 3; v.c = 4;
    return f(v);
}
