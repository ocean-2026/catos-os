/* case: 025-bitfield-var.c
 * category: bitfield
 * baseline: FAIL
 * feature: 位域变量定义
 */
int ce_main(int argc, char **argv) {
    struct s { int a:3; int b:4; } v;
    return v.a;
}
