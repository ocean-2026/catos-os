/* case: 293-global-scalar-mut.c
 * category: init-list
 * baseline: PASS
 * feature: 全局标量改写
 */
int g = 3; int ce_main(int argc, char **argv) { g = 7; return g; }
