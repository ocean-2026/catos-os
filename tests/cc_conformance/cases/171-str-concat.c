/* case: 171-str-concat.c
 * category: string-literal
 * baseline: FAIL
 * feature: 相邻字符串字面量拼接（缺口：字面量合并未支持）
 */
int ce_main(int argc, char **argv) { char s[] = "ab""cd"; return s[2]; }
