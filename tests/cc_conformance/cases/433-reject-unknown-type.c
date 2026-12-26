/* case: 433-reject-unknown-type.c
 * category: diagnostic
 * baseline: PASS
 * feature: 负向：未声明类型名，诊断定位出错标识符
 * expect: reject
 * diag: undeclared name
 */
int ce_main(int argc, char **argv) {
    bogus_type_t x;
    return 0;
}
