/* case: 014-logical-and.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 逻辑与 &&
 */
int ce_main(int argc, char **argv) {
    int a = 1; int b = 0;
    return a && b;
}
