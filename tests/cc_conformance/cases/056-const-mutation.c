/* case: 056-const-mutation.c
 * category: const-semantics
 * baseline: FAIL
 * feature: 对 const 量赋值：R2 起报错（不再静默接受）
 */
int ce_main(int argc, char **argv) {
    const int z = 3;
    z = 4;
    return z;
}
