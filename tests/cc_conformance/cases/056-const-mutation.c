/* case: 056-const-mutation.c
 * category: const-semantics
 * baseline: SEMI
 * feature: 对 const 量赋值：现状不报错（语义未强制）
 */
int ce_main(int argc, char **argv) {
    const int z = 3;
    z = 4;
    return z;
}
