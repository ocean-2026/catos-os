/* case: 160-void-func.c
 * category: func-pointer
 * baseline: PASS
 * feature: void 函数调用
 */
void f(void) { } int ce_main(int argc, char **argv) { f(); return 0; }
