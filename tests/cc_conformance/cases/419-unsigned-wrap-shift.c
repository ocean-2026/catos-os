/* case: 419-unsigned-wrap-shift.c
 * category: boundary
 * baseline: PASS
 * feature: 无符号回绕与 1<<31 移位边界
 */
int ce_main(int argc, char **argv) {
    unsigned u = 0u - 1u;
    unsigned sh = 1u << 31;
    return (int)(u & 1u) + (int)(sh >> 31);
}
