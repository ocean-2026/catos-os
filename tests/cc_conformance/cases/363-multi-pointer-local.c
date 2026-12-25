/* case: 363-multi-pointer-local.c
 * category: type-decl
 * baseline: PASS
 * feature: 一条声明并列多个局部指针 char *a, *b;
 * exit: 42
 */
int ce_main(int argc, char **argv) {
    char *a, *b;
    a = 0; b = 0;
    return 42;
}
