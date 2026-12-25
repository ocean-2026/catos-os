/* case: 377-struct-assign-16b-global.c
 * category: struct-member
 * baseline: PASS
 * feature: 整结构体赋值 16B（全局=局部，读成员）
 * exit: 10
 */
struct s16 { int a; int b; int c; int d; };
struct s16 g;
int ce_main(int argc, char **argv) {
    struct s16 v; v.a = 1; v.b = 2; v.c = 3; v.d = 4;
    g = v;
    return g.a + g.b + g.c + g.d;
}
