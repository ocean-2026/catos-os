/* case: 200-comp-mod.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 复合取模 %=
 */
int ce_main(int argc, char **argv) { int x = 17; x %= 5; return x; }
