/* case: 013-ternary.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 条件表达式 ?:
 */
int ce_main(int argc, char **argv) {
    int a = 2; int b = 5;
    return a > b ? a : b;
}
