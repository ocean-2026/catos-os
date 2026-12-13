/* case: 232-char-array-write.c
 * category: array-decay
 * baseline: PASS
 * feature: 字符数组写入回读
 */
int ce_main(int argc, char **argv) { char s[3]; s[0] = 'x'; return s[0]; }
