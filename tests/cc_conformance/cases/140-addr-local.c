/* case: 140-addr-local.c
 * category: pointer
 * baseline: PASS
 * feature: 取局部地址并比较
 */
int ce_main(int argc, char **argv) { int x = 3; int *p = &x; return p == &x; }
