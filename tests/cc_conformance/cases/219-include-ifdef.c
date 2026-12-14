/* case: 219-include-ifdef.c
 * category: preprocessor
 * baseline: PASS
 * feature: #include + #ifdef/#else 条件编译
 */
#include <limits.h>
int ce_main(int argc, char **argv) { #ifdef INT_MAX
 return INT_MAX;
#else
 return 0;
#endif
 }
