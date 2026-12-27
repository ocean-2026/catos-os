/* case: 439-nested-brace-3d.c
 * category: initializer
 * baseline: PASS
 * feature: 三维数组多层花括号 { { {..} } } 嵌套初始化与下标访问
 * exit: 9
 */
int g[2][2][2] = { { {1,2}, {3,4} }, { {5,6}, {7,8} } };
int ce_main(int argc, char **argv) {
    return g[1][0][1] + g[0][1][0];
}
