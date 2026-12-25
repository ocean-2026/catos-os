/* case: 386-struct-ret-two-calls.c
 * category: struct-member
 * baseline: PASS
 * feature: 连续两次结构体返回调用，临时槽互不干扰
 * exit: 9
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 4).x + mk(5, 6).y;
}
