/* case: 150-union.c
 * category: struct-member
 * baseline: PASS
 * feature: union 成员读写
 */
union u { int i; char c; };
int ce_main(int argc, char **argv) { union u x; x.i = 5; return x.i; }
