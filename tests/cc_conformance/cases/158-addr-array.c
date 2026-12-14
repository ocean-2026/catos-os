/* case: 158-addr-array.c
 * category: pointer
 * baseline: PASS
 * feature: 数组名取址比较
 */
int ce_main(int argc, char **argv) { int a[3]; return &a == a; }
