/* case: 267-preproc-object-arith.c
 * category: preprocessor
 * baseline: PASS
 * feature: 对象宏链式替换 N+5
 */
#define N 10
#define M N + 5
int ce_main(int argc, char **argv) { return M; }
