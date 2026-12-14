/* case: 085-bit-combo.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 按位与或异或组合
 */
int ce_main(int argc, char **argv) {
    int x = 12; int y = 10;
    return (x & y) | (x ^ y);
}
