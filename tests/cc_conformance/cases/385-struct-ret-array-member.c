/* case: 385-struct-ret-array-member.c
 * category: struct-member
 * baseline: PASS
 * feature: 含数组成员的结构体值返回，取尾部标量成员
 * exit: 9
 */
struct arr { int v[3]; int w; };
struct arr mk(int a0, int w) { struct arr r; r.v[0] = a0; r.v[1] = 5; r.v[2] = 6; r.w = w; return r; }
int ce_main(int argc, char **argv) {
    return mk(3, 9).w;
}
