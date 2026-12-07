/* case: 001-arith-add.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 整数加法 int+int
 */
int ce_main(int argc, char **argv) {
    int a = 3; int b = 4;
    int c = a + b;
    return c;
}
