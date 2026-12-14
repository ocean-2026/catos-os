/* case: 100-ternary-2.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 条件表达式二选一分支
 */
int ce_main(int argc, char **argv) {
    int a = 1; int b = 2;
    return a ? b : a;
}
