/* case: 401-scalar-chain-assign.c
 * category: arith-promotion
 * baseline: PASS
 * feature: 标量整数链式赋值 r = q = p（回归对照）
 * exit: 33
 */
int ce_main(int argc, char **argv) {
    int p = 11;
    int q, r;
    r = q = p;
    return r + q + p;
}
