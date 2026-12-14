/* case: 256-ptr-to-struct-array.c
 * category: pointer
 * baseline: FAIL
 * feature: 指向结构体数组的指针（缺口：常量表达式未知标识符）
 */
struct point { int x; }; struct point a[2]; struct point *p = a; int ce_main(int argc, char **argv) { p[1].x = 4; return p[1].x; }
