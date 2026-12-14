/* case: 093-paren-deref-minus.c
 * category: paren-deref-lvalue
 * baseline: PASS
 * feature: (*p) -= 1 括号解引用复合减
 */
int ce_main(int argc, char **argv) {
    int v = 5; int *p = &v;
    (*p) -= 1;
    return v;
}
