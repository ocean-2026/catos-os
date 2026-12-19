/* case: 307-double-cmp-all.c
 * category: double
 * baseline: PASS
 * feature: double 六种比较与取反
 * exit: 127
 */
int ce_main(int argc, char **argv) { int r = 0; if (1.5 < 2.5) r += 1; if (2.5 > 1.5) r += 2; if (1.5 <= 1.5) r += 4; if (2.5 >= 2.5) r += 8; if (1.5 == 1.5) r += 16; if (1.5 != 2.5) r += 32; if (!(1.5 > 2.5)) r += 64; return r; }
