/* case: 435-long-identifier-40.c
 * category: boundary
 * baseline: PASS
 * feature: 超过 31 字符的标识符（函数名 + 变量名）不再被符号表截断
 * exit: 42
 */
int an_extremely_long_identifier_name_that_exceeds_thirty_one_chars(void) {
    return 42;
}
int ce_main(int argc, char **argv) {
    int an_extremely_long_local_variable_name_over_thirty_one_chars = 7;
    return an_extremely_long_identifier_name_that_exceeds_thirty_one_chars()
           + an_extremely_long_local_variable_name_over_thirty_one_chars - 7;
}
