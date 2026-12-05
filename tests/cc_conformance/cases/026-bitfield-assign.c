/* case: 026-bitfield-assign.c
 * category: bitfield
 * baseline: FAIL
 * feature: 位域赋值
 */
int ce_main(int argc, char **argv) {
    struct s { int a:3; } v;
    v.a = 1;
    return v.a;
}
