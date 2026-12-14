/* case: 275-local-array-two.c
 * category: init-list
 * baseline: PASS
 * feature: 局部两元素数组求和
 */
int ce_main(int argc, char **argv) { int a[2] = { 8, 9 }; return a[0] + a[1]; }
