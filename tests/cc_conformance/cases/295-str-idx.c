/* case: 295-str-idx.c
 * category: string-literal
 * baseline: PASS
 * feature: const 字符串下标
 */
const char *s = "test"; int ce_main(int argc, char **argv) { return s[2]; }
