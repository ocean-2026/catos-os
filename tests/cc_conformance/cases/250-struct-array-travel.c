/* case: 250-struct-array-travel.c
 * category: struct-member
 * baseline: FAIL
 * feature: 结构体数组遍历（缺口：成员声明后类型限定未识别）
 */
struct point { int x; int y; }; struct point a[3]; a[0].x = 1; a[1].x = 2; a[2].x = 3; int ce_main(int argc, char **argv) { return a[2].x; }
