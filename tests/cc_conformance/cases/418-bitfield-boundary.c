/* case: 418-bitfield-boundary.c
 * category: boundary
 * baseline: PASS
 * feature: 1/3/1 位域边界读写
 */
struct B { unsigned a:1; unsigned b:3; unsigned c:1; };
int ce_main(int argc, char **argv) {
    struct B v;
    v.a = 1; v.b = 7; v.c = 1;
    return v.a + v.b + v.c;
}
