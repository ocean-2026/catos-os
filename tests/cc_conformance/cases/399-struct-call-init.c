/* case: 399-struct-call-init.c
 * category: struct-member
 * baseline: PASS
 * feature: 局部结构体声明用返回结构体的调用返回值初始化（sret 临时槽块拷贝）
 * exit: 7
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    struct p8 q = mk(3, 4);
    return q.x + q.y;
}
