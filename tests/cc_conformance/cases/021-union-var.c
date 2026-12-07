/* case: 021-union-var.c
 * category: union
 * baseline: FAIL
 * feature: union 变量与成员访问
 */
int ce_main(int argc, char **argv) {
    union u { int a; char b; } v;
    v.a = 1;
    return v.a;
}
