/* case: 146-fn-macro.c
 * category: preprocessor
 * baseline: PASS
 * feature: 函数式宏 #define ADD(a,b) 替换求值
 * exit: 3
 */
#define ADD(a, b) ((a) + (b))
int ce_main(int argc, char **argv) { return ADD(1, 2); }
