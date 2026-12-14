/* case: 086-logical-or.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 逻辑或 ||
 */
int ce_main(int argc, char **argv) {
    int a = 0; int b = 5;
    return a || b;
}
