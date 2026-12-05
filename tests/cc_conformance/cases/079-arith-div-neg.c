/* case: 079-arith-div-neg.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 负数除法截断向零 -17/5
 */
int ce_main(int argc, char **argv) {
    return -17 / 5;
}
