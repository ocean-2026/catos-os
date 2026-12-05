/* case: 040-brace-scalar.c
 * category: init-list
 * baseline: FAIL
 * feature: 标量花括号初始化（cc 拒绝）
 */
int ce_main(int argc, char **argv) {
    int x = { 5 };
    return x;
}
