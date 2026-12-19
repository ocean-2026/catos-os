/* case: 321-logical-fp.c
 * category: double
 * baseline: PASS
 * feature: 浮点值逻辑运算 && || !
 * exit: 7
 */
int ce_main(int argc, char **argv) { double z = 0.0; double w = 0.5; int r = 0; if (!z) r += 1; if (w && 1) r += 2; if (z || 0.25) r += 4; if (0.0) r += 8; return r; }
