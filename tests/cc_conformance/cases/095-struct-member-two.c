/* case: 095-struct-member-two.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体两成员求和
 */
struct point { int x; int y; };
int ce_main(int argc, char **argv) {
    struct point p; p.x = 3; p.y = 4;
    return p.x + p.y;
}
