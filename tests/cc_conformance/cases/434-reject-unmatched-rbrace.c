/* case: 434-reject-unmatched-rbrace.c
 * category: diagnostic
 * baseline: PASS
 * feature: 负向：多余右花括号，诊断给出见到的 punct
 * expect: reject
 * diag: type expected
 */
int ce_main(int argc, char **argv) {
    return 1;
}
}
