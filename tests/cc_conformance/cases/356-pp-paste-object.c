/* case: 356-pp-paste-object.c
 * category: preprocessor
 * baseline: PASS
 * feature: 对象式宏 ## 拼接字面量
 * exit: 12
 */
#define FOUR 1##2
int ce_main(int argc, char **argv) { int v = FOUR; return v; }
