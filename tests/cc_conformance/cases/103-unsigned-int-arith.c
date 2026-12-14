/* case: 103-unsigned-int-arith.c
 * category: arith-promotion
 * baseline: PASS
 * feature: unsigned int 减法
 */
int ce_main(int argc, char **argv) {
    unsigned u = 20;
    return u - 5;
}
