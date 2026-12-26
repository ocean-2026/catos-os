/* case: 402-pp-cond-skip-define.c
 * category: preprocessor
 * baseline: PASS
 * feature: #if 0 跳过分支内的 #define 不得注册（否则 M 被误认）
 * expect: reject
 */
#if 0
#define M 7
#endif
int ce_main(int argc, char **argv) { return M; }
