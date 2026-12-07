/* case: 015-long-type.c
 * category: int64
 * baseline: PASS
 * feature: long 类型声明（i386 ILP32，long 为 32 位）
 */
int ce_main(int argc, char **argv) {
    long x = 1;
    return (int)x;
}
