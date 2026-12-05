/* case: 019-int64-typedef.c
 * category: int64
 * baseline: FAIL
 * feature: int64_t 定宽类型
 */
int ce_main(int argc, char **argv) {
    int64_t x = 0;
    return (int)x;
}
