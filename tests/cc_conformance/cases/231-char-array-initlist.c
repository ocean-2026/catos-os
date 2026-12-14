/* case: 231-char-array-initlist.c
 * category: char-signedness
 * baseline: PASS
 * feature: 字符数组初始化列表
 */
char s[3] = { 'a', 'b', 'c' }; int ce_main(int argc, char **argv) { return s[2]; }
