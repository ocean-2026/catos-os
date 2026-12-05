/* case: 004-arith-div.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 有符号整数除法 idiv
 */
int ce_main(int argc, char **argv) {
    int a = 17; int b = 5;
    return a / b;
}
