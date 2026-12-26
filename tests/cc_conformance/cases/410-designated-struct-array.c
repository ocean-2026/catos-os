/* case: 410-designated-struct-array.c
 * category: initializer
 * baseline: PASS
 * feature: 本地结构体数组按 [k] = { .x = v, .y = v } 指定初始化（G-DI-3）
 * exit: 5
 */
struct P { int x; int y; };
int ce_main(int argc, char **argv) {
    struct P arr[3] = { [1] = { .x = 2, .y = 3 } };
    return arr[1].x + arr[1].y + arr[0].x;
}
