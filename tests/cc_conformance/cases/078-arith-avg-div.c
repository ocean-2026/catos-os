/* case: 078-arith-avg-div.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 复合表达式 (a+b)/2 除法
 */
int ce_main(int argc, char **argv) {
    int a = 15; int b = 8;
    return (a + b) / 2;
}
