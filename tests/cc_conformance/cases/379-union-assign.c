/* case: 379-union-assign.c
 * category: struct-member
 * baseline: PASS
 * feature: union 整赋值并读成员
 * exit: 42
 */
union uu { int i; char b[4]; };
union uu g;
int ce_main(int argc, char **argv) {
    union uu w; w.i = 42;
    g = w;
    return g.i;
}
