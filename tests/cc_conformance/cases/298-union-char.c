/* case: 298-union-char.c
 * category: struct-member
 * baseline: PASS
 * feature: union char 成员读写
 */
union u { int i; char c; }; union u x; int ce_main(int argc, char **argv) { x.c = 'a'; return x.c; }
