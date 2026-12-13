/* case: 290-char-const-neg.c
 * category: char-signedness
 * baseline: PASS
 * feature: char 负值加载
 */
int ce_main(int argc, char **argv) { char c = -1; return c; }
