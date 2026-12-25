/* rep3: 链式赋值（结构体，右结合）
 *   r = q = p;   等价于 r = (q = p);
 * 期望: r.x+r.y+q.x+q.y == (5+7)+(5+7) == 24
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 p; p.x = 5; p.y = 7;
    struct p8 q, r;
    r = q = p;
    return r.x + r.y + q.x + q.y;
}
