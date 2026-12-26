/* case: 432-reject-missing-semi.c
 * category: diagnostic
 * baseline: PASS
 * feature: 负向：声明末尾缺分号，诊断给出期望 token
 * expect: reject
 * diag: expected ;
 */
int ce_main(int argc, char **argv) {
    int a = 1
    return a;
}
