/* case: 080-arith-mod-neg.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 负数取模 -17 % 5
 */
int ce_main(int argc, char **argv) {
    return -17 % 5;
}
