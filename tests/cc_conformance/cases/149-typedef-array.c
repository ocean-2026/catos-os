/* case: 149-typedef-array.c
 * category: type-decl
 * baseline: FAIL
 * feature: typedef 数组类型（缺口：声明符数组维度未支持）
 */
typedef int arr3[3];
int ce_main(int argc, char **argv) { arr3 a = { 1, 2, 3 }; return a[2]; }
