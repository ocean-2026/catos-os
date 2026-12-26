/* case: 405-designated-initializer.c
 * category: initializer
 * baseline: FAIL
 * feature: 指定初始化器 .member = value（G-DI-1，未实现）
 */
struct D { int a; int b; };
int ce_main(int argc, char **argv) {
    struct D d = { .b = 2, .a = 3 };
    return d.a + d.b;
}
