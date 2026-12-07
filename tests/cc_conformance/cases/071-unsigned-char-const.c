/* case: 071-unsigned-char-const.c
 * category: char-signedness
 * baseline: PASS
 * feature: unsigned char 参与算术（零扩展后运算）
 */
int ce_main(int argc, char **argv) {
    unsigned char e = 7;
    unsigned char f = 8;
    return e + f;
}
