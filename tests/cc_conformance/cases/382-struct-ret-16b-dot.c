/* case: 382-struct-ret-16b-dot.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体值返回 16B，调用结果取首/末成员
 * exit: 9
 */
struct s16 { int a; int b; int c; int d; };
struct s16 mk(int a, int d) { struct s16 r; r.a = a; r.b = 2; r.c = 3; r.d = d; return r; }
int ce_main(int argc, char **argv) {
    return mk(1, 4).a + mk(5, 8).d;
}
