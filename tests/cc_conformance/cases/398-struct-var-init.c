/* case: 398-struct-var-init.c
 * category: struct-member
 * baseline: PASS
 * feature: 局部结构体声明用同类型结构体变量初始化（按值块拷贝）
 * exit: 12
 */
struct p8 { int x; int y; };
int ce_main(int argc, char **argv) {
    struct p8 b; b.x = 5; b.y = 7;
    struct p8 a = b;
    return a.x + a.y;
}
