/* case: 375-struct-byval-no-mutate.c
 * category: struct-member
 * baseline: PASS
 * feature: 按值传参不改调用方实参（副本独立）
 * exit: 5
 */
struct p8 { int x; int y; };
int f(struct p8 q) { q.x = 99; return q.y; }
int ce_main(int argc, char **argv) {
    struct p8 v; v.x = 5; v.y = 7;
    int r = f(v);
    return v.x;
}
