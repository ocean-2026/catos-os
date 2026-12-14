/* case: 161-const-global.c
 * category: const-semantics
 * baseline: PASS
 * feature: 全局 const 读取
 */
const int g = 9; int ce_main(int argc, char **argv) { return g; }
