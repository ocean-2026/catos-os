/* case: 374-union-byval.c
 * category: struct-member
 * baseline: PASS
 * feature: union 按值传参并读成员
 * exit: 42
 */
union uu { int i; char b[4]; };
int f(union uu q) { return q.i; }
int ce_main(int argc, char **argv) {
    union uu w; w.i = 42;
    return f(w);
}
