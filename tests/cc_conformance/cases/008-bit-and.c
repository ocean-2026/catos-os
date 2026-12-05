/* case: 008-bit-and.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 按位与 &
 */
int ce_main(int argc, char **argv) {
    int a = 12; int b = 10;
    return a & b;
}
