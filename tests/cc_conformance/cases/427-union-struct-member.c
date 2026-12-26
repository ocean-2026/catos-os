/* case: 427-union-struct-member.c
 * category: boundary
 * baseline: PASS
 * feature: union 内嵌 struct 二级成员访问
 */
union U { int i; struct { int lo; int hi; } s; };
int ce_main(int argc, char **argv) {
    union U u;
    u.s.lo = 4; u.s.hi = 5;
    return u.s.lo + u.s.hi;
}
