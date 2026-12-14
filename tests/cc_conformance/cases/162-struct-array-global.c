/* case: 162-struct-array-global.c
 * category: struct-member
 * baseline: PASS
 * feature: 全局结构体数组成员
 */
struct point { int x; }; struct point arr[2];
int ce_main(int argc, char **argv) { arr[0].x = 4; return arr[0].x; }
