/* case: 381-struct-ret-8b-dot.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体值返回 8B，调用结果直接取成员 .x
 * exit: 3
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 4).x;
}
