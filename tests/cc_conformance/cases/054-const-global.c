/* case: 054-const-global.c
 * category: const-semantics
 * baseline: PASS
 * feature: 全局 const 声明
 */
const int g = 5;
int ce_main(int argc, char **argv) { return g; }
