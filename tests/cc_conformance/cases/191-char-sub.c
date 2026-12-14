/* case: 191-char-sub.c
 * category: char-signedness
 * baseline: PASS
 * feature: 字符常量相减
 */
int ce_main(int argc, char **argv) { char a = 'b'; char c = 'a'; return a - c; }
