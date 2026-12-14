/* case: 182-array-size1.c
 * category: array-decay
 * baseline: PASS
 * feature: 单元素数组下标
 */
int ce_main(int argc, char **argv) { int a[1]; a[0] = 6; return a[0]; }
