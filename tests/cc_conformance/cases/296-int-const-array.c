/* case: 296-int-const-array.c
 * category: init-list
 * baseline: PASS
 * feature: const 整型数组相乘
 */
const int a[2] = { 2, 3 }; int ce_main(int argc, char **argv) { return a[0] * a[1]; }
