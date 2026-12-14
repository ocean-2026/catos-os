/* case: 082-cmp-lt.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 小于比较 <
 */
int ce_main(int argc, char **argv) {
    int a = 3; int b = 4;
    return a < b;
}
