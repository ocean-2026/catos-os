/* case: 250-struct-array-travel.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体数组遍历（用例修正：赋值必须写在函数内，文件作用域不是合法 C89）
 */
struct point { int x; int y; }; struct point a[3];
int ce_main(int argc, char **argv) { a[0].x = 1; a[1].x = 2; a[2].x = 3; return a[2].x; }
