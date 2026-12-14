/* case: 278-long-arith.c
 * category: arith-promotion
 * baseline: PASS
 * feature: long 算术转换
 */
long l = 20000; int ce_main(int argc, char **argv) { return (int)(l + 1); }
