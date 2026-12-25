/* case: 354-pp-paste-suffix.c
 * category: preprocessor
 * baseline: PASS
 * feature: 函数式宏 ## 形参拼接数字后缀
 * exit: 7
 */
#define SUF(x) x##1
int x1 = 7;
int ce_main(int argc, char **argv) { return SUF(x); }
