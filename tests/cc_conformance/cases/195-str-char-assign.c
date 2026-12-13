/* case: 195-str-char-assign.c
 * category: string-literal
 * baseline: PASS
 * feature: 字符串元素改写回读
 */
int ce_main(int argc, char **argv) { char s[] = "hello"; s[0] = 'H'; return s[0]; }
