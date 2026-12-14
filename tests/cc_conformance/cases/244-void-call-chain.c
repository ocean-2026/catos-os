/* case: 244-void-call-chain.c
 * category: func-pointer
 * baseline: PASS
 * feature: void 函数链式调用
 */
void g(void) { } void f(void) { g(); } int ce_main(int argc, char **argv) { f(); return 0; }
