/* case: 196-local-block-fn.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数内局部块调用
 */
void f(void) { int x = 1; } int ce_main(int argc, char **argv) { f(); return 0; }
