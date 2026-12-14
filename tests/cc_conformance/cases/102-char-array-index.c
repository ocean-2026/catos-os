/* case: 102-char-array-index.c
 * category: char-signedness
 * baseline: PASS
 * feature: 字符数组下标写入回读
 */
int ce_main(int argc, char **argv) {
    char s[3]; s[1] = 'b';
    return s[1];
}
