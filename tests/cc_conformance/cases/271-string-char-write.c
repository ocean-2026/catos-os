/* case: 271-string-char-write.c
 * category: string-literal
 * baseline: PASS
 * feature: 字符串元素改写回读 2
 */
int ce_main(int argc, char **argv) { char s[] = "abc"; s[1] = 'z'; return s[1]; }
