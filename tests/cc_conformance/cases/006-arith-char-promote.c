/* case: 006-arith-char-promote.c
 * category: arith-promotion
 * baseline: PASS
 * feature: char 提升到 int 再参与运算
 */
int ce_main(int argc, char **argv) {
    char c = 'a';
    int r = c + 1;
    return r;
}
