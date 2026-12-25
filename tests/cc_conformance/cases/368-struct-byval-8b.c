/* case: 368-struct-byval-8b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体按值传参 8B（两成员求和）
 * exit: 12
 */
struct p8 { int x; int y; };
int f(struct p8 q) { return q.x + q.y; }
int ce_main(int argc, char **argv) {
    struct p8 v; v.x = 5; v.y = 7;
    return f(v);
}
