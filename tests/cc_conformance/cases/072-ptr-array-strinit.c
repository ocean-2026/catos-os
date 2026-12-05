/* case: 072-ptr-array-strinit.c
 * category: init-list
 * baseline: PASS
 * feature: 局部指针数组用字符串字面量花括号初始化并下标读取
 */
int ce_main(int argc, char **argv) {
    static const char *dirs[] = { "aa/", "bb/", "", 0 };
    const char *p = dirs[1];
    int n = 0;
    if (p) n = 1;
    return n;
}
