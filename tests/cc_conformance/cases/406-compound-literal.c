/* case: 406-compound-literal.c
 * category: initializer
 * baseline: FAIL
 * feature: 复合字面量 (int[]){1,2,3}（G-CL-1，未实现）
 */
int ce_main(int argc, char **argv) {
    int *p = (int[]){1, 2, 3};
    return p[1];
}
