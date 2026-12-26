/* case: 413-long-id-string-escape.c
 * category: boundary
 * baseline: PASS
 * feature: 长标识符与混合转义字符串字面量
 */
int ce_main(int argc, char **argv) {
    int probe_identifier_name_413 = 7;
    char s[] = "tab\tnew\nquote\"";
    return probe_identifier_name_413 + s[1];
}
