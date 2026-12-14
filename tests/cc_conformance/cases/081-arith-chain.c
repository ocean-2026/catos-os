/* case: 081-arith-chain.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 乘加复合表达式 a+b*c
 */
int ce_main(int argc, char **argv) {
    int a = 3; int b = 4; int c = 5;
    return a + b * c;
}
