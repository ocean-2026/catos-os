/* case: 128-unsigned-long.c
 * category: arith-promotion
 * baseline: PASS
 * feature: unsigned long 声明与转换
 */
int ce_main(int argc, char **argv) { unsigned long ul = 1000000000u; return (int)ul; }
