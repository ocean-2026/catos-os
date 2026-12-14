/* case: 257-sizeof-double.c
 * category: arith-promotion
 * baseline: FAIL
 * feature: sizeof(double)（缺口：double 类型未实现）
 */
int ce_main(int argc, char **argv) { return (int)sizeof(double); }
