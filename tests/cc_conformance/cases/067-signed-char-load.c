/* case: 067-signed-char-load.c
 * category: char-signedness
 * baseline: PASS
 * feature: signed char 加载按符号扩展 movsx
 */
int ce_main(int argc, char **argv) {
    signed char a = -1;
    int x = a;
    return x;
}
