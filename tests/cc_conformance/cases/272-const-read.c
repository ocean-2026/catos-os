/* case: 272-const-read.c
 * category: const-semantics
 * baseline: PASS
 * feature: const 标量读取
 */
const int c = 8; int ce_main(int argc, char **argv) { return c + 1; }
