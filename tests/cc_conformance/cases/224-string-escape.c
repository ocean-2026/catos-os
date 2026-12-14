/* case: 224-string-escape.c
 * category: string-literal
 * baseline: PASS
 * feature: 字符串内反斜杠转义
 */
int ce_main(int argc, char **argv) { char s[] = "a\\b"; return s[1]; }
