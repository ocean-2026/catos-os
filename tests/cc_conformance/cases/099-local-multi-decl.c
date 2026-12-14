/* case: 099-local-multi-decl.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 一行多局部声明求和
 */
int ce_main(int argc, char **argv) {
    int x = 1; int y = 2; int z = 3;
    return x + y + z;
}
