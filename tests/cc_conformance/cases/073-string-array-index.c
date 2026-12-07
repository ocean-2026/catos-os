/* case: 073-string-array-index.c
 * category: init-list
 * baseline: PASS
 * feature: 指针数组元素（字符串）二次下标取字符
 */
int ce_main(int argc, char **argv) {
    static const char *t[] = { "abc", "def" };
    char c = t[1][0];
    return c;
}
