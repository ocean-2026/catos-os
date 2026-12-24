/* case: 345-unsigned-shr.c
 * category: unsigned
 * baseline: PASS
 * feature: unsigned 右移逻辑移位
 * exit: 42
 */
int ce_main(int argc, char **argv) { unsigned int u = 0x80000000u; if ((u >> 1) == 0x40000000u) return 42; return 1; }
