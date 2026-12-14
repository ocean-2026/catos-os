/* case: 173-nested-block.c
 * category: control-flow
 * baseline: PASS
 * feature: 嵌套块作用域
 */
int ce_main(int argc, char **argv) { int x = 1; { int y = 2; x += y; } return x; }
