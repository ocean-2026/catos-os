/* case: 429-string-escapes.c
 * category: boundary
 * baseline: PASS
 * feature: 字符串内多转义序列混合
 */
int ce_main(int argc, char **argv) {
    char s[] = "a\rb\tc\nd\\e\'f\"g";
    int r = s[0] + s[3];
    return r;
}
