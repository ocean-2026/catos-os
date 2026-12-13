/* case: 246-nested-block-2.c
 * category: control-flow
 * baseline: PASS
 * feature: 两层嵌套块作用域
 */
int ce_main(int argc, char **argv) { int x = 0; { int a = 1; { int b = 2; x = a + b; } } return x; }
