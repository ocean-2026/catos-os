/* case: 042-brace-string.c
 * category: init-list
 * baseline: PASS
 * feature: 字符数组字符串字面量初始化
 */
char g_s[] = "abc";
int ce_main(int argc, char **argv) { return g_s[0]; }
