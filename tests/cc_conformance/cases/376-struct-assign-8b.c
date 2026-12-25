/* case: 376-struct-assign-8b.c
 * category: struct-member
 * baseline: PASS
 * feature: 整结构体赋值 8B（局部=局部，读成员）
 * exit: 12
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 q; q.x = 5; q.y = 7;
    struct p8 r; r = q;
    return r.x + r.y;
}
