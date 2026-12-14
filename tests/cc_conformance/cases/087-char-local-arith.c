/* case: 087-char-local-arith.c
 * category: char-signedness
 * baseline: PASS
 * feature: char 局部量参与算术
 */
int ce_main(int argc, char **argv) {
    char c = 'a';
    return c + 2;
}
