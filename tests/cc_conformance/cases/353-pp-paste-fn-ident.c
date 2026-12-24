/* case: 353-pp-paste-fn-ident.c
 * category: preprocessor
 * baseline: PASS
 * feature: 函数式宏 ## 拼接两个形参为标识符
 * exit: 42
 */
#define CAT2(a, b) a##b
int foobar = 42;
int ce_main(int argc, char **argv) { return CAT2(foo, bar); }
