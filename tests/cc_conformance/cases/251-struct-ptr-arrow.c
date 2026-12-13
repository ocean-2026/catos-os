/* case: 251-struct-ptr-arrow.c
 * category: struct-member
 * baseline: FAIL
 * feature: 结构体指针 -> 成员（缺口：取址非常量表达式）
 */
struct point { int x; }; struct point p; struct point *q = &p; int ce_main(int argc, char **argv) { q->x = 5; return q->x; }
