/* case: 372-struct-byval-nested.c
 * category: struct-member
 * baseline: PASS
 * feature: 嵌套结构体按值传参（外层+内层成员求和）
 * exit: 10
 */
struct inner { int u; int v; };
struct outer { int x; struct inner i; int z; };
int f(struct outer q) { return q.x + q.i.u + q.i.v + q.z; }
int ce_main(int argc, char **argv) {
    struct outer w; w.x = 1; w.i.u = 2; w.i.v = 3; w.z = 4;
    return f(w);
}
