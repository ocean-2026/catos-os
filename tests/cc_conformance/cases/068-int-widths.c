/* case: 068-int-widths.c
 * category: int-width
 * baseline: PASS
 * feature: short/long/signed/unsigned long 声明与转换（ILP32）
 */
int ce_main(int argc, char **argv) {
    short a = -1;
    long b = 40000;
    signed int c = 5;
    unsigned long d = 6u;
    return a + (int)b + c + (int)d;
}
