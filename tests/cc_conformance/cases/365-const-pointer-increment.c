/* case: 365-const-pointer-increment.c
 * category: type-decl
 * baseline: PASS
 * feature: const 局部指针增量赋值（char * const p; p += 2）
 * exit: 108
 */
int ce_main(int argc, char **argv) {
    char s[] = "hello";
    char * const p = s;
    p += 2;
    return p[0];
}
