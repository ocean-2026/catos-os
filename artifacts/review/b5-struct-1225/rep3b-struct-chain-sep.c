/* rep3b: 链式赋值（结构体）—— 声明分开写，隔离多声明符干扰 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 p; p.x = 5; p.y = 7;
    struct p8 q;
    struct p8 r;
    r = q = p;
    return r.x + r.y + q.x + q.y;
}
