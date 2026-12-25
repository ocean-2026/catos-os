/* case: 394-struct-bare-arg-regress.c
 * category: struct-member
 * baseline: PASS
 * feature: 裸结构体变量按值传参回归（成员表达式加固后仍命中块推送）
 * exit: 12
 */
struct p8 { int x; int y; };
int f(struct p8 q) { return q.x + q.y; }
int ce_main(int argc, char **argv) {
    struct p8 v; v.x = 5; v.y = 7;
    return f(v);
}
