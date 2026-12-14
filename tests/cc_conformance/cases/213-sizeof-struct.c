/* case: 213-sizeof-struct.c
 * category: sizeof
 * baseline: PASS
 * feature: sizeof 结构体类型
 */
struct point { int x; int y; }; int ce_main(int argc, char **argv) { return (int)sizeof(struct point); }
