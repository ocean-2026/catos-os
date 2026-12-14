/* case: 262-sizeof-char-arr.c
 * category: sizeof
 * baseline: PASS
 * feature: sizeof 字符数组
 */
int ce_main(int argc, char **argv) { char s[] = "abc"; return (int)sizeof(s); }
