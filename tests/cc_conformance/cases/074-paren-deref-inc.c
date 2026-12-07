/* case: 074-paren-deref-inc.c
 * category: paren-deref-lvalue
 * baseline: PASS
 * feature: (*p)++ 括号解引用自增
 */
int ce_main(int argc, char **argv) {
    int v = 3; int *p = &v;
    (*p)++;
    return v;
}
