/* case: 193-array-of-ptr.c
 * category: array-decay
 * baseline: PASS
 * feature: 指针数组字符串下标
 */
int ce_main(int argc, char **argv) { const char *t[2] = { "x", "y" }; return t[1][0]; }
