/* case: 348-double-nan-cmp.c
 * category: double
 * baseline: PASS
 * feature: NaN 无序比较：== 假、!= 真、四序假
 * exit: 42
 */
int ce_main(int argc, char **argv) { double z = 0.0; double n = z / z; if (n == n) return 1; if (!(n != n)) return 2; if (n < 1.0) return 3; if (n <= 1.0) return 4; if (n > 1.0) return 5; if (n >= 1.0) return 6; return 42; }
