/* case: 172-multi-decl.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 多个局部声明求和
 */
int ce_main(int argc, char **argv) { int a = 1; int b = 2; int c = 3; return a + b + c; }
