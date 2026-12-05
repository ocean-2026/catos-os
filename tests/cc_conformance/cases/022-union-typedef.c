/* case: 022-union-typedef.c
 * category: union
 * baseline: FAIL
 * feature: typedef union
 */
typedef union { int a; } u_t;
int ce_main(int argc, char **argv) { return 0; }
