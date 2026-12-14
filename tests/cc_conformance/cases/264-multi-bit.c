/* case: 264-multi-bit.c
 * category: bitwise
 * baseline: PASS
 * feature: 混合位或与位与
 */
int ce_main(int argc, char **argv) { int x = 6; return x | x & x; }
