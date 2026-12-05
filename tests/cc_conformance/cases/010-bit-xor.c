/* case: 010-bit-xor.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 按位异或 ^
 */
int ce_main(int argc, char **argv) {
    int a = 12; int b = 10;
    return a ^ b;
}
