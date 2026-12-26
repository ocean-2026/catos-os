/* case: 415-deep-struct-chain.c
 * category: boundary
 * baseline: PASS
 * feature: 三层嵌套结构体成员链穿透
 */
struct Inner { int x; int y; };
struct Middle { struct Inner in; int z; };
struct Outer { struct Middle mid; int w; };
int ce_main(int argc, char **argv) {
    struct Outer o;
    o.mid.in.x = 3; o.mid.in.y = 4; o.mid.z = 5; o.w = 6;
    return o.mid.in.x + o.mid.in.y + o.mid.z + o.w;
}
