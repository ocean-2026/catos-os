/* rep1: 结构体声明初始化——用同类型结构体变量初始化
 *   struct p8 b; b.x = 5; b.y = 7;
 *   struct p8 a = b;
 * 期望: a.x + a.y == 12
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 b; b.x = 5; b.y = 7;
    struct p8 a = b;
    return a.x + a.y;
}
