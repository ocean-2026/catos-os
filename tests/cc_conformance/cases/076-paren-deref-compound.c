/* case: 076-paren-deref-compound.c
 * category: paren-deref-lvalue
 * baseline: PASS
 * feature: (*p) += v 括号解引用复合赋值
 */
int ce_main(int argc, char **argv) {
    int v = 3; int *p = &v;
    (*p) += 2;
    return v;
}
