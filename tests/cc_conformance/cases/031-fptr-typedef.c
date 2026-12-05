/* case: 031-fptr-typedef.c
 * category: func-pointer
 * baseline: FAIL
 * feature: typedef 函数指针
 */
typedef int (*fp_t)(int, int);
int ce_main(int argc, char **argv) { return 0; }
