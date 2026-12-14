/* case: 297-union-read.c
 * category: struct-member
 * baseline: PASS
 * feature: union int 成员读写
 */
union u { int i; char c; }; union u x; int ce_main(int argc, char **argv) { x.i = 9; return x.i; }
