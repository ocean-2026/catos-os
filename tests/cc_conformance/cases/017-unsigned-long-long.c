/* case: 017-unsigned-long-long.c
 * category: int64
 * baseline: FAIL
 * feature: unsigned long long
 */
int ce_main(int argc, char **argv) {
    unsigned long long x = 1;
    return (int)x;
}
