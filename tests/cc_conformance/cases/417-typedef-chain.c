/* case: 417-typedef-chain.c
 * category: boundary
 * baseline: PASS
 * feature: 三层 typedef 别名链
 */
typedef int I;
typedef I I2;
typedef I2 I3;
int ce_main(int argc, char **argv) {
    I3 v = 9;
    I2 w = v + 1;
    return (int)w;
}
