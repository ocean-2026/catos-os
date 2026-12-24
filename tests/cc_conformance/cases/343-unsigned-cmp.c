/* case: 343-unsigned-cmp.c
 * category: unsigned
 * baseline: PASS
 * feature: unsigned 大于 0u 走无符号比较
 * exit: 42
 */
int ce_main(int argc, char **argv) { unsigned int u = 0xffffffffu; if (u > 0u) return 42; return 1; }
