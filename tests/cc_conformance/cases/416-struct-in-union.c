/* case: 416-struct-in-union.c
 * category: boundary
 * baseline: PASS
 * feature: union 内嵌结构体成员访问
 */
struct P { int a; int b; };
union U { struct P p; int raw; };
int ce_main(int argc, char **argv) {
    union U u;
    u.p.a = 2; u.p.b = 3;
    return u.p.a + u.p.b;
}
