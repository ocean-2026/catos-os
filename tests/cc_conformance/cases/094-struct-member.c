/* case: 094-struct-member.c
 * category: struct-member
 * baseline: PASS
 * feature: 结构体普通成员写入读取
 */
struct point { int x; int y; };
int ce_main(int argc, char **argv) {
    struct point p; p.x = 3;
    return p.x;
}
