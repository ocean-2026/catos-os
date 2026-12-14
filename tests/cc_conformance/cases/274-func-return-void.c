/* case: 274-func-return-void.c
 * category: func-pointer
 * baseline: PASS
 * feature: void 函数声明调用
 */
void f(void) { } int ce_main(int argc, char **argv) { f(); return 0; }
