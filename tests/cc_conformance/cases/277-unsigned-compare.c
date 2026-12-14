/* case: 277-unsigned-compare.c
 * category: arith-promotion
 * baseline: PASS
 * feature: unsigned 大小比较
 */
unsigned a = 10; unsigned b = 20; int ce_main(int argc, char **argv) { return a < b; }
