/* case: 208-multi-return.c
 * category: func-pointer
 * baseline: PASS
 * feature: 函数多 return 分支
 */
int f(int x) { if (x > 0) return 1; return 0; } int ce_main(int argc, char **argv) { return f(5); }
