/* case: 121-struct-array.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体数组下标成员
 */
struct point { int x; int y; }; struct point pts[3];
int ce_main(int argc, char **argv) { pts[0].x = 7; return pts[0].x; }
