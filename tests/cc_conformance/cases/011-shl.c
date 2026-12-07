/* case: 011-shl.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 左移 <<
 */
int ce_main(int argc, char **argv) {
    int a = 3;
    return a << 2;
}
