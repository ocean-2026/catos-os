/* case: 098-global-scalar-mut.c
 * category: init-list
 * baseline: PASS
 * feature: 全局标量在主函数内改写
 */
int g = 2;
int ce_main(int argc, char **argv) {
    g = 5;
    return g;
}
