/* case: 066-unsigned-char-load.c
 * category: char-signedness
 * baseline: PASS
 * feature: unsigned char 加载按零扩展 movzx（200 不被符号化成 -56）
 */
int ce_main(int argc, char **argv) {
    unsigned char c = 200;
    int x = c;
    return x;
}
