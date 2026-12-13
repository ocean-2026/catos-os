/* case: 104-nested-call.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数嵌套调用 f1(f2(x))
 */
int f2(int x) { return x + 1; }
int f1(int x) { return f2(x); }
int ce_main(int argc, char **argv) {
    return f1(4);
}
