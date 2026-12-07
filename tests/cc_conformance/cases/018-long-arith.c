/* case: 018-long-arith.c
 * category: int64
 * baseline: PASS
 * feature: long 算术表达式（32 位）
 */
int ce_main(int argc, char **argv) {
    long a = 1; long b = 2;
    return (int)(a + b);
}
