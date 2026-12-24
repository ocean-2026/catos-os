/* case: 355-pp-paste-number.c
 * category: preprocessor
 * baseline: PASS
 * feature: 函数式宏 ## 拼接数字字面量
 * exit: 1234
 */
#define CAT2(a, b) a##b
int ce_main(int argc, char **argv) { int v = CAT2(12, 34); return v; }
