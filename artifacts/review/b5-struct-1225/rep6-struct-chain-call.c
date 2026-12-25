/* rep6: 链式赋值，内层 RHS 为返回结构体的调用
 *   q = mk(5,6); r = q;  这里写成 r = q = mk(5,6)
 * 期望: r.x+r.y+q.x+q.y == (5+6)+(5+6) == 22
 */
struct p8 { int x; int y; };
struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }
int ce_main(int argc, char **argv) {
    struct p8 q, r;
    r = q = mk(5, 6);
    return r.x + r.y + q.x + q.y;
}
