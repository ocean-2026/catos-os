/* rep7: 三层链式结构体赋值 a = b = c = p
 * 期望: a.x+a.y+b.x+b.y+c.x+c.y == 3*(5+7) == 36
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 p; p.x = 5; p.y = 7;
    struct p8 a, b, c;
    a = b = c = p;
    return a.x + a.y + b.x + b.y + c.x + c.y;
}
