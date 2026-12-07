/* case: 056-const-mutation.c
 * category: const-semantics
 * baseline: PASS
 * feature: 对 const 量赋值：必须被拒绝（R2 起报错）
 * expect: reject
 */
int ce_main(int argc, char **argv) {
    const int z = 3;
    z = 4;
    return z;
}
