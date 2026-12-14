/* case: 292-array-size2.c
 * category: array-decay
 * baseline: PASS
 * feature: 两元素数组下标回读
 */
int ce_main(int argc, char **argv) { int a[2]; a[1] = 5; return a[1]; }
