/* case: 344-unsigned-div.c
 * category: unsigned
 * baseline: PASS
 * feature: unsigned 除法走 div 而非 idiv
 * exit: 42
 */
int ce_main(int argc, char **argv) { unsigned int u = 0x80000000u; u = u / 2u; if (u == 0x40000000u) return 42; return 1; }
