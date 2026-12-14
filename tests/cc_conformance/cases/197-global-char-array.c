/* case: 197-global-char-array.c
 * category: string-literal
 * baseline: PASS
 * feature: 全局字符数组读取
 */
char g[] = "abc"; int ce_main(int argc, char **argv) { return g[0]; }
