/* case: 127-long-long.c
 * category: arith-promotion
 * baseline: PASS
 * feature: long long 声明与转换
 */
int ce_main(int argc, char **argv) { long long ll = 4000000000LL; return (int)ll; }
