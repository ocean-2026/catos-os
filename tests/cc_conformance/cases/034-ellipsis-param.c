/* case: 034-ellipsis-param.c
 * category: variadic
 * baseline: FAIL
 * feature: 省略号形参 ...
 */
int f(int x, ...) { return x; }
int ce_main(int argc, char **argv) { return f(1); }
