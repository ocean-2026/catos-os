/* case: 406-compound-literal.c
 * category: initializer
 * baseline: PASS
 * feature: 复合字面量 (int[]){1,2,3} 作为右值落到匿名对象地址（G-CL-1）
 * exit: 2
 */
int ce_main(int argc, char **argv) {
    int *p = (int[]){1, 2, 3};
    return p[1];
}
