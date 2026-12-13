/* case: 281-array-ptr-decay.c
 * category: array-decay
 * baseline: PASS
 * feature: 数组退化指针下标
 */
int ce_main(int argc, char **argv) { int a[3] = { 1, 2, 3 }; int *p = a; return p[2]; }
