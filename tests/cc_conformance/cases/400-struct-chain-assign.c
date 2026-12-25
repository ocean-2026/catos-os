/* case: 400-struct-chain-assign.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体链式赋值 r = q = p（右结合，内层先赋值再块拷贝）
 * exit: 24
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 p; p.x = 5; p.y = 7;
    struct p8 q, r;
    r = q = p;
    return r.x + r.y + q.x + q.y;
}
