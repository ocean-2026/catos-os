/* case: 300-array-of-ptr-2.c
 * category: array-decay
 * baseline: PASS
 * feature: 指针数组字符串二次下标
 */
const char *t[2] = { "ab", "cd" }; int ce_main(int argc, char **argv) { return t[0][1]; }
