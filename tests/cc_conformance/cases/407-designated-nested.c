/* case: 407-designated-nested.c
 * category: initializer
 * baseline: PASS
 * feature: 嵌套指定初始化：数组元素 [k] = { .x = v, .y = v }（G-DI-2）
 * exit: 10
 */
struct P { int x; int y; };
int ce_main(int argc, char **argv) {
    struct P a[2] = { [0] = { .x = 1, .y = 2 }, { .x = 3, .y = 4 } };
    return a[0].x + a[0].y + a[1].x + a[1].y;
}
