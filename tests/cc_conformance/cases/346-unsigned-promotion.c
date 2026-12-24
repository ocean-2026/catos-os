/* case: 346-unsigned-promotion.c
 * category: unsigned
 * baseline: PASS
 * feature: 有符号/无符号混合提升为无符号
 * exit: 42
 */
int ce_main(int argc, char **argv) { int s = -1; unsigned int u = 0x80000000u; if (s < u) return 1; return 42; }
