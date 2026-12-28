/* case: 440-long-typedef-label-name.c
 * category: boundary
 * baseline: PASS
 * feature: 超过 31 字符的 typedef 别名名与 goto 标签名不再被截断（52/55 字符）
 * exit: 7
 */
typedef int an_extremely_long_typedef_alias_name_over_thirty_one;
int ce_main(int argc, char **argv) {
    an_extremely_long_typedef_alias_name_over_thirty_one v = 7;
    goto an_extremely_long_goto_label_name_over_thirty_one_chars;
    v = 3;
an_extremely_long_goto_label_name_over_thirty_one_chars:
    return v;
}
