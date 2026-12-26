/* case: 430-typedef-struct-tag.c
 * category: boundary
 * baseline: PASS
 * feature: typedef 结构体标签与类型同名
 */
typedef struct Pt { int x; int y; } Pt;
int ce_main(int argc, char **argv) {
    Pt p; p.x = 5; p.y = 6;
    return p.x + p.y;
}
