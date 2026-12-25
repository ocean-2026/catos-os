/* rep2: 结构体声明初始化——用返回结构体的函数返回值初始化
 *   struct p8 q = mk(3, 4);
 * 期望: q.x + q.y == 7
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    struct p8 q = mk(3, 4);
    return q.x + q.y;
}
