/* case: 388-struct-assign-call-16b.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体赋值接收返回调用 16B
 * exit: 5
 */
struct s16 { int a; int b; int c; int d; };
struct s16 mk(int a, int d) { struct s16 r; r.a = a; r.b = 2; r.c = 3; r.d = d; return r; }
int ce_main(int argc, char **argv) {
    struct s16 q; q = mk(1, 4);
    return q.a + q.d;
}
