/* case: 007-arith-unsigned.c
 * category: arith-promotion
 * baseline: PASS
 * feature: unsigned int 算术转换
 */
int ce_main(int argc, char **argv) {
    unsigned u = 10u;
    int r = u - 3;
    return r;
}
