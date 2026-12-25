/* case: 364-multi-pointer-global.c
 * category: type-decl
 * baseline: PASS
 * feature: 一条声明并列多个全局指针 char *ga, *gb;
 * exit: 42
 */
char *ga, *gb;
int ce_main(int argc, char **argv) {
    ga = 0; gb = 0;
    return 42;
}
