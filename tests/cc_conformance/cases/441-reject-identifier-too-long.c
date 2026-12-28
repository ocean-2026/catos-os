/* case: 441-reject-identifier-too-long.c
 * category: diagnostic
 * baseline: PASS
 * feature: 负向：75 字符局部变量名超过 NAME_MAX，诊断 identifier too long
 * expect: reject
 * diag: identifier too long
 */
int ce_main(int argc, char **argv) {
    int an_extremely_long_local_variable_name_over_sixty_four_chars_long_0123456789;
    return 0;
}
