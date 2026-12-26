/* case: 426-struct-array-init.c
 * category: boundary
 * baseline: PASS
 * feature: 结构体数组初始化列表
 */
struct Pt { int x; int y; };
int ce_main(int argc, char **argv) {
    struct Pt arr[3] = { {1, 2}, {3, 4}, {5, 6} };
    return arr[0].x + arr[2].y;
}
