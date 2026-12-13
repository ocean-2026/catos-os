/* case: 142-const-str-idx.c
 * category: string-literal
 * baseline: PASS
 * feature: const char* 下标取字符
 */
int ce_main(int argc, char **argv) { const char *s = "ab"; return s[0]; }
