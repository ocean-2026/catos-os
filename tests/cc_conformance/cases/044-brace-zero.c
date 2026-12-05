/* case: 044-brace-zero.c
 * category: init-list
 * baseline: PASS
 * feature: 全零数组初始化列表
 */
int ce_main(int argc, char **argv) {
    int z[3] = { 0, 0, 0 };
    return z[2];
}
