/* case: 146-fn-macro.c
 * category: preprocessor
 * baseline: FAIL
 * feature: 函数式宏 #define ADD(a,b)（缺口：function-like 宏未支持）
 */
#define ADD(a, b) ((a) + (b))
int ce_main(int argc, char **argv) { return ADD(1, 2); }
