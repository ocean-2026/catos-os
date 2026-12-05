/* case: 053-const-local.c
 * category: const-semantics
 * baseline: PASS
 * feature: 局部 const 声明（接受，忽略只读检查）
 */
int ce_main(int argc, char **argv) {
    const int z = 7;
    return z;
}
