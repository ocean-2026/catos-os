/* case: 248-typedef-fptr.c
 * category: type-decl
 * baseline: PASS
 * feature: typedef 函数指针类型（编译级）
 */
typedef int (*fp_t)(int, int); int ce_main(int argc, char **argv) { return 0; }
