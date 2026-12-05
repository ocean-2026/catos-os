/* case: 075-paren-deref-assign.c
 * category: paren-deref-lvalue
 * baseline: PASS
 * feature: (*p) = v 括号解引用赋值
 */
int ce_main(int argc, char **argv) {
    int v = 3; int *p = &v;
    (*p) = 7;
    return v;
}
