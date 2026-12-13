/* case: 130-global-string.c
 * category: string-literal
 * baseline: PASS
 * feature: 全局字符数组字符串初始化
 */
char g[] = "abc";
int ce_main(int argc, char **argv) { return g[2]; }
